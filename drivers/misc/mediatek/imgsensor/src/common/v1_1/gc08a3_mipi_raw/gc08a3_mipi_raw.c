// SPDX-License-Identifier: GPL-2.0
/* GC08A3 (XDF-N1 front) - settings recovered from stock 4.14.141 */
#define XC_NAME "gc08a3"
#include "../xdf_cam_core_pre.inc"
#include "../xdf_cam_tables.h"

static const struct xc_info_t xc_info = {
	.sensor_id = GC08A3_SENSOR_ID, .checksum = 0xe5d32119,
	.pre   = {280000000, 3640, 2548, 1632, 1224, 136800000, 0x55, 300},
	.cap   = {280000000, 3640, 2548, 3264, 2448, 268800000, 0x55, 300},
	.video = {280000000, 3640, 2548, 3264, 2448, 268800000, 0x55, 300},
	.hs    = {280000000, 3640, 2548, 1632, 1224, 136800000, 0x55, 300},
	.slim  = {280000000, 3640, 2548, 1280, 720, 111600000, 0x55, 300},
	.ae_shut_delay = 0, .ae_gain_delay = 0, .ae_isp_delay = 2,
	.mode_num = 5,
	.cap_delay = 2, .pre_delay = 2, .video_delay = 2,
	.hs_delay = 2, .slim_delay = 2,
	.margin = 16, .min_shutter = 2, .max_frame_length = 0xfffe,
	.drive = ISP_DRIVING_6MA, .iface = SENSOR_INTERFACE_TYPE_MIPI,
	.mipi_type = MIPI_OPHY_NCSI2, .settle_mode = MIPI_SETTLEDELAY_AUTO,
	.format = SENSOR_OUTPUT_FORMAT_RAW_R, .mclk = 24,
	.lanes = SENSOR_MIPI_4_LANE,
	.i2c_addr = {0x62, 0x20, 0x22, 0x24, 0xff},
};

static struct SENSOR_WINSIZE_INFO_STRUCT xc_winsize[5] = {
	{3264, 2448, 0, 0, 3264, 2448, 1632, 1224, 0, 0, 1632, 1224, 0, 0, 1632, 1224},
	{3264, 2448, 0, 0, 3264, 2448, 3264, 2448, 0, 0, 3264, 2448, 0, 0, 3264, 2448},
	{3264, 2448, 0, 0, 3264, 2448, 3264, 2448, 0, 0, 3264, 2448, 0, 0, 3264, 2448},
	{3264, 2448, 0, 0, 3264, 2448, 1632, 1224, 0, 0, 1632, 1224, 0, 0, 1632, 1224},
	{3264, 2448, 0, 0, 3264, 2448, 1632, 1224, 176, 252, 1280, 720, 0, 0, 1280, 720},
};

#include "../xdf_cam_core.inc"

static u32 xc_read_id(void)
{
	return (xc_rd8(0x03f0) << 8) | xc_rd8(0x03f1);
}

static void xc_init(void)
{
	XC_TABLE(gc08a3_init);
}

static void xc_set_gain_reg(u16 gain)
{
	if (gain < 64)
		gain = 64;
	if (gain > 1024)
		gain = 1024;
	xc_wr16(0x0204, gain * 16);
}

static void xc_test_pattern(int on)
{
	xc_wr8(0x008c, on ? 1 : 0);
}

/* gc08a3 mode tables carry their own 0x0100 stream off/on writes. */
static void xc_mode_apply(enum MSDK_SCENARIO_ID_ENUM s)
{
	switch (s) {
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG:
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW:
		XC_TABLE(gc08a3_cap);
		break;
	case MSDK_SCENARIO_ID_SLIM_VIDEO:
		XC_TABLE(gc08a3_slim);
		break;
	default:
		XC_TABLE(gc08a3_pre);
		break;
	}
}

/* stock gc08a3 feature 3103/3104 touched no registers */
static void xc_stream(int on)
{
}

UINT32 GC08A3_MIPI_RAW_SensorInit(struct SENSOR_FUNCTION_STRUCT **pfFunc)
{
	if (pfFunc)
		*pfFunc = &xc_func;
	return ERROR_NONE;
}
