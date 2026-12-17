// SPDX-License-Identifier: GPL-2.0
/* S5K3L2 (XDF-N1 back) - settings recovered from stock 4.14.141 */
#define XC_NAME "s5k3l2"
#include "../xdf_cam_core_pre.inc"
#include "../xdf_cam_tables.h"

static const struct xc_info_t xc_info = {
	.sensor_id = S5K3L2_SENSOR_ID, .checksum = 0x752cfcc1,
	.pre   = {432000000, 5504, 2616, 2096, 1552, 0, 0x55, 300},
	.cap   = {432000000, 4512, 3180, 4192, 3104, 0, 0x55, 300},
	.video = {432000000, 4512, 3180, 4192, 3104, 0, 0x55, 300},
	.hs    = {448000000, 4560, 818, 640, 480, 0, 0x55, 1200},
	.slim  = {432000000, 5504, 2616, 2096, 1552, 0, 0x55, 300},
	.ae_shut_delay = 0, .ae_gain_delay = 0, .ae_isp_delay = 2,
	.mode_num = 5,
	.cap_delay = 3, .pre_delay = 3, .video_delay = 2,
	.hs_delay = 3, .slim_delay = 3,
	.margin = 16, .min_shutter = 3, .max_frame_length = 0xffff,
	.drive = ISP_DRIVING_8MA, .iface = SENSOR_INTERFACE_TYPE_MIPI,
	.mipi_type = MIPI_OPHY_NCSI2, .settle_mode = MIPI_SETTLEDELAY_MANUAL,
	.format = SENSOR_OUTPUT_FORMAT_RAW_Gr, .mclk = 24,
	.lanes = SENSOR_MIPI_4_LANE,
	.i2c_addr = {0x20, 0x5a, 0xff, 0xff, 0xff},
};

static struct SENSOR_WINSIZE_INFO_STRUCT xc_winsize[5] = {
	{4192, 3104, 0, 0, 4192, 3104, 2096, 1552, 0, 0, 2096, 1552, 0, 0, 2096, 1552},
	{4192, 3104, 0, 0, 4192, 3104, 4192, 3104, 0, 0, 4192, 3104, 0, 0, 4192, 3104},
	{4192, 3104, 0, 0, 4192, 3104, 4192, 3104, 0, 0, 4192, 3104, 0, 0, 4192, 3104},
	{4192, 3104, 174, 108, 3888, 2928, 648, 488, 0, 0, 648, 488, 4, 4, 640, 480},
	{4192, 3104, 0, 0, 4192, 3104, 2096, 1552, 0, 0, 2096, 1552, 0, 0, 2096, 1552},
};

#include "../xdf_cam_core.inc"

static u32 xc_read_id(void)
{
	return (xc_rd8(0x0000) << 8) | xc_rd8(0x0001);
}

static void xc_init(void)
{
	/* stock: 6028/602a/6f12 soft reset, 3 ms, then the init table */
	/* the first three table entries are that reset */
	xc_write_table(s5k3l2_init, 3);
	mdelay(3);
	xc_write_table(s5k3l2_init + 3, ARRAY_SIZE(s5k3l2_init) - 3);
}

static void xc_set_gain_reg(u16 gain)
{
	u16 reg = gain / 2;	/* gain base 64 -> sensor base 32 */

	if (reg < 0x10)
		reg = 0x10;
	xc_wr16(0x0204, reg);
}

static void xc_test_pattern(int on)
{
	xc_wr16(0x6028, 0xd000);
	xc_wr16(0x602a, 0x0600);
	xc_wr16(0x6f12, on ? 0x0002 : 0x0000);
}

/* stock: after stream off, poll frame count (0x0005) for 0xff */
static void xc_wait_streamoff(void)
{
	int i;

	for (i = 0; i < 50; i++) {
		if (xc_rd8(0x0005) == 0xff)
			return;
		mdelay(1);
	}
	pr_info("s5k3l2: stream off wait timeout\n");
}

static void xc_stream(int on)
{
	xc_wr8(0x0100, on ? 0x01 : 0x00);
	if (!on)
		xc_wait_streamoff();
}

static void xc_mode_apply(enum MSDK_SCENARIO_ID_ENUM s)
{
	xc_stream(0);
	switch (s) {
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG:
		XC_TABLE(s5k3l2_cap);
		break;
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW:
		XC_TABLE(s5k3l2_video);
		break;
	case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO:
		XC_TABLE(s5k3l2_hs);
		break;
	case MSDK_SCENARIO_ID_SLIM_VIDEO:
		XC_TABLE(s5k3l2_slim);
		break;
	default:
		XC_TABLE(s5k3l2_pre);
		break;
	}
	xc_stream(1);
}

UINT32 S5K3L2_MIPI_RAW_SensorInit(struct SENSOR_FUNCTION_STRUCT **pfFunc)
{
	if (pfFunc)
		*pfFunc = &xc_func;
	return ERROR_NONE;
}
