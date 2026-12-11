/* SPDX-License-Identifier: GPL-3.0-or-later */

/* Uploads a Ma'at image into the SRAM of a KryoFlux board through the
 * SAM-BA boot ROM and starts it (docs/spec/07-host-upload.md).
 *
 * It only ever writes SRAM from 0x00202000 upwards: there is no code
 * path that reaches the flash or SAM-BA's own work area. It refuses a
 * board that runs the official firmware (bcdDevice 1.00); such a board
 * needs its RESET button pressed first.
 *
 * Usage: maat_upload [-s serial] [-n] <maat.bin>
 *   -s serial  serial number to write into the image header (max 31 chars)
 *   -n         upload and verify, but don't start the image
 */

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "usb_util.h"

#define LOAD_ADDRESS 0x00202000u
#define SRAM_END 0x00210000u
#define HEADER_SIZE 0x40u
#define SERIAL_OFFSET 0x10u
#define SERIAL_SIZE 32u
#define SIZE_OFFSET 0x30u
#define IO_TIMEOUT_MS 2000u
#define UPLOAD_TRIES 3

static usb_cdc_t   samba;
static usb_spill_t spill;

static int samba_command(const char *text)
{ return usb_cdc_write(&samba, (const uint8_t *)text, (int)strlen(text), IO_TIMEOUT_MS); }

/* Reads up to a "\n\r" terminator (SAM-BA's line ending). */
static int samba_read_line(char *out, size_t cap)
{
    size_t len = 0;

    while(len + 1 < cap)
    {
        uint8_t byte;
        int     ret = usb_cdc_read(&samba, &spill, &byte, 1, IO_TIMEOUT_MS);

        if(ret != 0) return ret;

        if(byte == '\r' && len > 0 && out[len - 1] == '\n')
        {
            len--;

            break;
        }

        out[len++] = (char)byte;
    }

    out[len] = 0;

    return 0;
}

static int samba_send_file(const uint8_t *image, uint32_t size)
{
    char command[32];
    int  ret;

    snprintf(command, sizeof(command), "S%08X,%08X#", LOAD_ADDRESS, size);

    if((ret = samba_command(command)) != 0) return ret;

    return usb_cdc_write(&samba, image, (int)size, IO_TIMEOUT_MS);
}

static int samba_receive_file(uint32_t address, uint8_t *out, uint32_t size)
{
    char command[32];
    int  ret;

    /* The boot ROM mishandles USB reads whose size is a power of two
     * above 32 bytes (a known SAM-BA quirk): read one byte on its own. */
    if(size > 32 && (size & (size - 1)) == 0)
    {
        if((ret = samba_receive_file(address, out, 1)) != 0) return ret;

        address++;
        out++;
        size--;
    }

    snprintf(command, sizeof(command), "R%08X,%08X#", address, size);

    if((ret = samba_command(command)) != 0) return ret;

    return usb_cdc_read(&samba, &spill, out, (int)size, IO_TIMEOUT_MS);
}

static bool wait_for_device(libusb_context *ctx, uint16_t vid, uint16_t pid, unsigned timeout_ms)
{
    for(unsigned waited = 0; waited <= timeout_ms; waited += 50)
    {
        if(usb_present(ctx, vid, pid))
        {
            printf("Ma'at enumerated after about %u ms\n", waited);

            return true;
        }

        usleep(50000);
    }

    return false;
}

int main(int argc, char **argv)
{
    const char *serial = NULL;
    bool        start  = true;
    int         opt;

    while((opt = getopt(argc, argv, "s:n")) != -1)
    {
        if(opt == 's')
            serial = optarg;
        else if(opt == 'n')
            start = false;
        else
            return 2;
    }

    if(optind + 1 != argc)
    {
        fprintf(stderr, "usage: maat_upload [-s serial] [-n] <maat.bin>\n");

        return 2;
    }

    static uint8_t image[SRAM_END - LOAD_ADDRESS];
    static uint8_t readback[SRAM_END - LOAD_ADDRESS];
    FILE          *file = fopen(argv[optind], "rb");

    if(!file)
    {
        perror(argv[optind]);

        return 1;
    }

    size_t size = fread(image, 1, sizeof(image), file);
    bool   full = size == sizeof(image) && fgetc(file) != EOF;

    fclose(file);

    if(full || size < HEADER_SIZE || memcmp(image + 4, "MAAT", 4) != 0)
    {
        fprintf(stderr, "%s is not a Ma'at image that fits in SRAM\n", argv[optind]);

        return 1;
    }

    uint32_t header_size = image[SIZE_OFFSET] | image[SIZE_OFFSET + 1] << 8 | image[SIZE_OFFSET + 2] << 16 |
                           (uint32_t)image[SIZE_OFFSET + 3] << 24;

    if(header_size != size)
    {
        fprintf(stderr, "image header says %u bytes, file has %zu\n", header_size, size);

        return 1;
    }

    if(serial)
    {
        if(strlen(serial) >= SERIAL_SIZE)
        {
            fprintf(stderr, "serial number is longer than %u characters\n", SERIAL_SIZE - 1);

            return 1;
        }

        memset(image + SERIAL_OFFSET, 0, SERIAL_SIZE);
        memcpy(image + SERIAL_OFFSET, serial, strlen(serial));
    }

    libusb_context *ctx;

    if(libusb_init(&ctx) != 0)
    {
        fprintf(stderr, "cannot initialise libusb\n");

        return 1;
    }

    int ret = usb_cdc_open(ctx, USB_ID_SAMBA_VID, USB_ID_SAMBA_PID, &samba);

    if(ret != 0)
    {
        fprintf(stderr, "no board in SAM-BA mode found: %s\n", libusb_strerror(ret));

        return 1;
    }

    if(samba.bcd_device != USB_BCD_SAMBA)
    {
        fprintf(stderr,
                "the board is not running the SAM-BA boot ROM (bcdDevice %04x): press its RESET button and retry\n",
                samba.bcd_device);
        usb_cdc_close(&samba);

        return 1;
    }

    if((ret = usb_cdc_claim(&samba)) != 0)
    {
        fprintf(stderr, "cannot claim the SAM-BA interfaces: %s\n", libusb_strerror(ret));

        return 1;
    }

    char line[128];

    if((ret = samba_command("N#")) != 0 || (ret = samba_read_line(line, sizeof(line))) != 0 ||
       (ret = samba_command("V#")) != 0 || (ret = samba_read_line(line, sizeof(line))) != 0)
    {
        fprintf(stderr, "SAM-BA does not answer: %s\n", libusb_strerror(ret));

        return 1;
    }

    printf("SAM-BA version: %s\n", line);

    bool verified = false;

    for(int attempt = 1; attempt <= UPLOAD_TRIES && !verified; attempt++)
    {
        struct timespec begin, end;

        clock_gettime(CLOCK_MONOTONIC, &begin);

        if((ret = samba_send_file(image, (uint32_t)size)) != 0 ||
           (ret = samba_receive_file(LOAD_ADDRESS, readback, (uint32_t)size)) != 0)
        {
            fprintf(stderr, "attempt %d: transfer failed: %s\n", attempt, libusb_strerror(ret));

            continue;
        }

        clock_gettime(CLOCK_MONOTONIC, &end);
        verified = memcmp(image, readback, size) == 0;

        long ms = (end.tv_sec - begin.tv_sec) * 1000 + (end.tv_nsec - begin.tv_nsec) / 1000000;

        printf("attempt %d: %zu bytes at 0x%08X, %s (%ld ms)\n", attempt, size, LOAD_ADDRESS,
               verified ? "verified" : "MISMATCH", ms);
    }

    if(!verified)
    {
        fprintf(stderr, "upload failed: press the board's RESET button and retry\n");

        return 1;
    }

    if(!start)
    {
        usb_cdc_close(&samba);

        return 0;
    }

    snprintf(line, sizeof(line), "G%08X#", LOAD_ADDRESS);

    if((ret = samba_command(line)) != 0)
    {
        fprintf(stderr, "cannot start the image: %s\n", libusb_strerror(ret));

        return 1;
    }

    usb_cdc_close(&samba);

    if(!wait_for_device(ctx, USB_ID_MAAT_VID, USB_ID_MAAT_PID, 3000))
    {
        fprintf(stderr, "Ma'at did not enumerate within 3 s\n");

        return 1;
    }

    libusb_exit(ctx);

    return 0;
}
