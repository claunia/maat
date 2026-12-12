/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "gw_framing.h"
#include "gw_protocol.h"
#include "test_framework.h"

static void test_valid_frame(void)
{
    uint8_t           buf[] = {GW_CMD_SELECT, 4, 0x01, 0x00};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_OK);
    CHECK(consumed == 4);
    CHECK(frame.cmd == GW_CMD_SELECT);
    CHECK(frame.len == 4);
    CHECK(frame.args[0] == 0x01);
    CHECK(frame.args[1] == 0x00);
}

static void test_incomplete_header(void)
{
    uint8_t           buf[] = {GW_CMD_SELECT};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_INCOMPLETE);
    CHECK(consumed == 0);
}

static void test_incomplete_body(void)
{
    uint8_t           buf[] = {GW_CMD_SELECT, 4, 0x01}; /* len says 4, only 3 bytes present */
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_INCOMPLETE);
    CHECK(consumed == 0);
}

static void test_len_below_minimum(void)
{
    uint8_t           buf[] = {GW_CMD_SELECT, 1};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_BAD_COMMAND);
    CHECK(consumed == sizeof(buf)); /* no frame boundary left: everything is dropped */
}

static void test_cmd_above_max_cmd(void)
{
    uint8_t           buf[] = {GW_MAX_CMD + 1, 2};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_BAD_COMMAND);
    CHECK(consumed == 2);
}

static void test_cmd_at_max_cmd_boundary(void)
{
    uint8_t           buf[] = {GW_MAX_CMD, 2};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(buf, sizeof(buf), &frame, &consumed);

    CHECK(r == GW_PARSE_OK);
    CHECK(consumed == 2);
    CHECK(frame.cmd == GW_MAX_CMD);
}

static void test_maat_extension_command(void)
{
    uint8_t           ext[]      = {MAAT_CMD_SET_FLUX_ENCODING, 6, 1, 5, 20, 0};
    uint8_t           reserved[] = {MAAT_CMD_SET_FLUX_ENCODING + 1, 2};
    uint8_t           old[]      = {0x80, 2};
    gw_frame_t        frame;
    uint32_t          consumed;
    gw_parse_result_t r = gw_framing_parse(ext, sizeof(ext), &frame, &consumed);

    CHECK(r == GW_PARSE_OK);
    CHECK(consumed == sizeof(ext));
    CHECK(frame.cmd == MAAT_CMD_SET_FLUX_ENCODING);
    CHECK(frame.args[1] == 5);

    r = gw_framing_parse(reserved, sizeof(reserved), &frame, &consumed);
    CHECK(r == GW_PARSE_BAD_COMMAND);
    CHECK(consumed == 2);

    /* The interim number, before the third-party range was assigned. */
    r = gw_framing_parse(old, sizeof(old), &frame, &consumed);
    CHECK(r == GW_PARSE_BAD_COMMAND);
    CHECK(consumed == 2);
}

static void test_build_response(void)
{
    uint8_t  out[16];
    uint8_t  data[] = {0xAA, 0xBB};
    uint32_t len    = gw_framing_build_response(GW_CMD_GET_INFO, GW_ACK_OKAY, data, sizeof(data), out);

    CHECK(len == 4);
    CHECK(out[0] == GW_CMD_GET_INFO);
    CHECK(out[1] == GW_ACK_OKAY);
    CHECK(out[2] == 0xAA);
    CHECK(out[3] == 0xBB);
}

int main(void)
{
    test_valid_frame();
    test_incomplete_header();
    test_incomplete_body();
    test_len_below_minimum();
    test_cmd_above_max_cmd();
    test_cmd_at_max_cmd_boundary();
    test_maat_extension_command();
    test_build_response();

    return maat_test_failures;
}
