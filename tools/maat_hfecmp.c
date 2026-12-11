/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Compares flux captured from a Gotek with the HFE image the Gotek was
 * serving, bit cell for bit cell. This is the reference check for flux
 * capture (AGENTS.md, Testing): the image's bitstream is known exactly,
 * so every interval between two flux transitions must come out as the
 * same whole number of bit cells.
 *
 * Usage: maat_hfecmp <image.hfe> <cyl>:<head>:<events> [...]
 *
 * <events> is a file written by "maat_test read <revs> <file>": one line
 * per event, "F <ticks>" for a flux interval and "I <ticks>" for an index
 * pulse that many ticks after the previous flux. Read at least two
 * revolutions, so one of them lies between two index pulses.
 *
 * Each revolution between two index pulses is compared on its own. The
 * bit cell length is taken from the capture itself (index period divided
 * by the number of cells in the track), because the emulator's clock is
 * not exactly nominal. Exit status: 0 if every interval matches.
 *
 * Only HFE version 1 images are understood (no HFEv3 opcodes).
 */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HFE_BLOCK 512u
#define HFE_SIDE_BLOCK 256u
#define HFE_TRACKS 9u      /* header: number of tracks */
#define HFE_SIDES 10u      /* header: number of sides */
#define HFE_BITRATE 12u    /* header: kbit/s, little-endian 16 bits */
#define HFE_TRACK_LIST 18u /* header: block number of the track table */
#define MAX_ALIGN_SEARCH 8 /* transitions the track start may be off by */

typedef struct
{
    uint32_t *items;
    size_t    count;
    size_t    capacity;
} list_t;

static void list_add(list_t *list, uint32_t value)
{
    if(list->count == list->capacity)
    {
        list->capacity = list->capacity ? list->capacity * 2 : 4096;
        list->items    = realloc(list->items, list->capacity * sizeof(uint32_t));

        if(!list->items)
        {
            fprintf(stderr, "out of memory\n");
            exit(2);
        }
    }

    list->items[list->count++] = value;
}

static uint8_t *load_file(const char *path, size_t *size)
{
    FILE    *file = fopen(path, "rb");
    uint8_t *data;
    long     length;

    if(!file || fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0)
    {
        perror(path);
        exit(2);
    }

    rewind(file);
    data = malloc((size_t)length + 1);

    if(!data || fread(data, 1, (size_t)length, file) != (size_t)length)
    {
        perror(path);
        exit(2);
    }

    fclose(file);
    *size = (size_t)length;

    return data;
}

static unsigned get16(const uint8_t *p) { return p[0] | p[1] << 8; }

/* Fills `gaps` with the distances, in bit cells, between consecutive set
 * cells of one track side, going round the track once: the last entry
 * is the distance from the last set cell back to the first. Returns the
 * number of cells in the track, or 0 if the image has no such track. */
static uint32_t hfe_track_gaps(const uint8_t *image, size_t size, unsigned cyl, unsigned head, list_t *gaps)
{
    size_t   table, offset, side_bytes, done = 0;
    uint32_t cells = 0, first = 0, previous = 0;
    bool     seen = false;

    if(size < HFE_BLOCK || memcmp(image, "HXCPICFE", 8) != 0 || image[8] != 0)
    {
        fprintf(stderr, "not an HFE version 1 image\n");
        exit(2);
    }

    if(cyl >= image[HFE_TRACKS] || head >= image[HFE_SIDES]) return 0;

    table = (size_t)get16(image + HFE_TRACK_LIST) * HFE_BLOCK + (size_t)cyl * 4;

    if(table + 4 > size) return 0;

    offset     = (size_t)get16(image + table) * HFE_BLOCK;
    side_bytes = get16(image + table + 2) / 2u;

    /* The two sides alternate in 256-byte halves of each 512-byte block.
     * Bits go out least significant first. */
    while(done < side_bytes)
    {
        size_t chunk = side_bytes - done < HFE_SIDE_BLOCK ? side_bytes - done : HFE_SIDE_BLOCK;
        size_t start = offset + (done / HFE_SIDE_BLOCK) * HFE_BLOCK + head * HFE_SIDE_BLOCK;

        if(start + chunk > size) return 0;

        for(size_t i = 0; i < chunk; i++)
            for(unsigned bit = 0; bit < 8; bit++, cells++)
            {
                if(!(image[start + i] >> bit & 1)) continue;

                if(seen)
                    list_add(gaps, cells - previous);
                else
                    first = cells;

                seen     = true;
                previous = cells;
            }

        done += chunk;
    }

    if(seen) list_add(gaps, cells - previous + first);

    return cells;
}

/* Reads a maat_test event file into absolute times, in sample ticks. */
static void load_events(const char *path, list_t *flux, list_t *index)
{
    FILE    *file = fopen(path, "r");
    char     kind;
    uint32_t ticks, position = 0;

    if(!file)
    {
        perror(path);
        exit(2);
    }

    while(fscanf(file, " %c %u", &kind, &ticks) == 2)
    {
        if(kind == 'F')
            list_add(flux, position += ticks);
        else if(kind == 'I')
            list_add(index, position + ticks);
    }

    fclose(file);
}

/* Compares one revolution. Returns the number of intervals that differ,
 * counting the ones the capture is missing. */
static size_t compare_revolution(const list_t *flux, uint32_t begin, uint32_t end, const list_t *gaps, uint32_t cells,
                                 size_t *compared, double *worst_ticks, double *cell_ticks)
{
    double   cell  = (double)(end - begin) / cells;
    size_t   first = 0, best = SIZE_MAX, count;
    int32_t *got;

    while(first < flux->count && flux->items[first] < begin) first++;

    /* One revolution has as many intervals as the track has set cells;
     * the last one ends at the first transition of the next revolution. */
    count = flux->count - first > gaps->count ? gaps->count : (flux->count - first ? flux->count - first - 1 : 0);
    got   = malloc((count + 1) * sizeof(int32_t));

    *worst_ticks = 0;
    *cell_ticks  = cell;
    *compared    = gaps->count;

    for(size_t i = 0; i < count; i++)
    {
        double exact = (flux->items[first + i + 1] - flux->items[first + i]) / cell;
        double whole = round(exact);

        got[i] = (int32_t)whole;

        if(fabs(exact - whole) * cell > *worst_ticks) *worst_ticks = fabs(exact - whole) * cell;
    }

    /* The index pulse isn't exactly at the first cell of the track: try
     * the few alignments around it. */
    for(int shift = -MAX_ALIGN_SEARCH; shift <= MAX_ALIGN_SEARCH; shift++)
    {
        size_t differing = gaps->count - count;

        for(size_t i = 0; i < count; i++)
        {
            size_t at = (size_t)(((long long)i + shift + (long long)gaps->count) % (long long)gaps->count);

            if((uint32_t)got[i] != gaps->items[at]) differing++;
        }

        if(differing < best) best = differing;
    }

    free(got);

    return best;
}

int main(int argc, char **argv)
{
    uint8_t *image;
    size_t   image_size, total = 0, total_differing = 0;

    if(argc < 3)
    {
        fprintf(stderr, "usage: maat_hfecmp <image.hfe> <cyl>:<head>:<events> [...]\n");

        return 2;
    }

    image = load_file(argv[1], &image_size);
    printf("%s: %u tracks, %u sides, %u kbit/s\n", argv[1], image[HFE_TRACKS], image[HFE_SIDES],
           get16(image + HFE_BITRATE));

    for(int arg = 2; arg < argc; arg++)
    {
        list_t   gaps = {0}, flux = {0}, index = {0};
        unsigned cyl, head;
        int      path_at = 0;
        uint32_t cells;

        if(sscanf(argv[arg], "%u:%u:%n", &cyl, &head, &path_at) != 2 || !path_at || !argv[arg][path_at])
        {
            fprintf(stderr, "%s: expected <cyl>:<head>:<events file>\n", argv[arg]);

            return 2;
        }

        cells = hfe_track_gaps(image, image_size, cyl, head, &gaps);
        load_events(argv[arg] + path_at, &flux, &index);

        if(cells == 0 || gaps.count == 0)
        {
            fprintf(stderr, "cylinder %u head %u: not in the image, or no flux on it\n", cyl, head);

            return 2;
        }

        if(index.count < 2)
        {
            printf("cylinder %u head %u: %zu index pulses in the capture, no complete revolution\n", cyl, head,
                   index.count);
            total_differing++;
        }

        for(size_t rev = 0; rev + 1 < index.count; rev++)
        {
            size_t compared, differing;
            double worst, cell;

            differing = compare_revolution(&flux, index.items[rev], index.items[rev + 1], &gaps, cells, &compared,
                                           &worst, &cell);
            total += compared;
            total_differing += differing;

            printf("cylinder %u head %u revolution %zu: %zu intervals, %zu differ; bit cell %.3f ticks, "
                   "worst deviation %.1f ticks\n",
                   cyl, head, rev, compared, differing, cell, worst);
        }

        free(gaps.items);
        free(flux.items);
        free(index.items);
    }

    printf("total: %zu intervals compared, %zu differ: %s\n", total, total_differing,
           total_differing ? "MISMATCH" : "match");
    free(image);

    return total_differing ? 1 : 0;
}
