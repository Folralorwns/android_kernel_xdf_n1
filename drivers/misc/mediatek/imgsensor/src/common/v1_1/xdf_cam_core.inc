static DEFINE_SPINLOCK(xc_lock);
static struct {
	u8 i2c_id, mode;
	u32 shutter, pclk, frame_length, line_length, min_frame_length;
	u16 gain, current_fps;
	bool autoflicker;
	enum MSDK_SCENARIO_ID_ENUM scenario;
} xc = { .current_fps = 300 };

static u16 xc_rd8(u16 addr)
{
	u8 cmd[2] = { addr >> 8, addr & 0xff };
	u8 v = 0;

	iReadRegI2C(cmd, 2, &v, 1, xc.i2c_id);
	return v;
}

static void xc_wr8(u16 addr, u8 val)
{
	u8 cmd[3] = { addr >> 8, addr & 0xff, val };

	iWriteRegI2C(cmd, 3, xc.i2c_id);
}

static void xc_wr16(u16 addr, u16 val)
{
	u8 cmd[4] = { addr >> 8, addr & 0xff, val >> 8, val & 0xff };

	iWriteRegI2C(cmd, 4, xc.i2c_id);
}

static void xc_write_table(const struct xdf_reg *t, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		if (t[i].len == 2)
			xc_wr16(t[i].addr, t[i].val);
		else
			xc_wr8(t[i].addr, t[i].val);
	}
}
#define XC_TABLE(t) xc_write_table(t, ARRAY_SIZE(t))

static const struct xc_mode *xc_mode_of(enum MSDK_SCENARIO_ID_ENUM s)
{
	switch (s) {
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG: return &xc_info.cap;
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW: return &xc_info.video;
	case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO: return &xc_info.hs;
	case MSDK_SCENARIO_ID_SLIM_VIDEO: return &xc_info.slim;
	default: return &xc_info.pre;
	}
}

static int xc_win_idx(enum MSDK_SCENARIO_ID_ENUM s)
{
	switch (s) {
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG: return 1;
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW: return 2;
	case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO: return 3;
	case MSDK_SCENARIO_ID_SLIM_VIDEO: return 4;
	default: return 0;
	}
}

static void xc_write_fl(void)
{
	xc_wr16(0x0340, xc.frame_length & 0xffff);
}

static void xc_set_shutter(u32 shutter)
{
	u32 fl;

	spin_lock(&xc_lock);
	if (shutter < xc_info.min_shutter)
		shutter = xc_info.min_shutter;
	if (shutter > xc_info.max_frame_length - xc_info.margin)
		shutter = xc_info.max_frame_length - xc_info.margin;
	xc.shutter = shutter;
	fl = shutter + xc_info.margin;
	if (fl < xc.min_frame_length)
		fl = xc.min_frame_length;
	xc.frame_length = fl;
	spin_unlock(&xc_lock);

	xc_write_fl();
	xc_wr16(0x0202, shutter & 0xffff);
}

static void xc_set_max_fps(enum MSDK_SCENARIO_ID_ENUM s, u32 fps)
{
	const struct xc_mode *m = xc_mode_of(s);
	u32 fl;

	if (!fps)
		return;
	fl = m->pclk / fps * 10 / m->linelength;
	if (fl < m->framelength)
		fl = m->framelength;
	spin_lock(&xc_lock);
	xc.frame_length = fl;
	xc.min_frame_length = fl;
	spin_unlock(&xc_lock);
	xc_write_fl();
}

static u32 xc_find_id(void)
{
	int i, r;
	u32 id = 0;

	for (i = 0; xc_info.i2c_addr[i] != 0xff && i < 5; i++) {
		xc.i2c_id = xc_info.i2c_addr[i];
		for (r = 0; r < 2; r++) {
			id = xc_read_id();
			if (id == xc_info.sensor_id) {
				pr_info("%s: id 0x%x at 0x%x\n", XC_NAME, id,
					xc.i2c_id);
				return id;
			}
		}
		pr_info("%s: probe 0x%x got 0x%x\n", XC_NAME, xc.i2c_id, id);
	}
	return 0xffffffff;
}

static void xc_load_mode(enum MSDK_SCENARIO_ID_ENUM s)
{
	const struct xc_mode *m = xc_mode_of(s);

	spin_lock(&xc_lock);
	xc.scenario = s;
	xc.pclk = m->pclk;
	xc.line_length = m->linelength;
	xc.frame_length = m->framelength;
	xc.min_frame_length = m->framelength;
	xc.autoflicker = true;
	spin_unlock(&xc_lock);
}

static kal_uint32 xc_open(void)
{
	if (xc_find_id() != xc_info.sensor_id)
		return ERROR_SENSOR_CONNECT_FAIL;
	xc_init();
	xc_load_mode(MSDK_SCENARIO_ID_CAMERA_PREVIEW);
	xc.gain = 0x100;
	xc.current_fps = xc_info.pre.max_fps;
	return ERROR_NONE;
}

static kal_uint32 xc_close(void)
{
	return ERROR_NONE;
}

static kal_uint32 xc_get_resolution(MSDK_SENSOR_RESOLUTION_INFO_STRUCT *r)
{
	r->SensorFullWidth = xc_info.cap.grab_w;
	r->SensorFullHeight = xc_info.cap.grab_h;
	r->SensorPreviewWidth = xc_info.pre.grab_w;
	r->SensorPreviewHeight = xc_info.pre.grab_h;
	r->SensorVideoWidth = xc_info.video.grab_w;
	r->SensorVideoHeight = xc_info.video.grab_h;
	r->SensorHighSpeedVideoWidth = xc_info.hs.grab_w;
	r->SensorHighSpeedVideoHeight = xc_info.hs.grab_h;
	r->SensorSlimVideoWidth = xc_info.slim.grab_w;
	r->SensorSlimVideoHeight = xc_info.slim.grab_h;
	return ERROR_NONE;
}

static kal_uint32 xc_get_info(enum MSDK_SCENARIO_ID_ENUM s,
	MSDK_SENSOR_INFO_STRUCT *si, MSDK_SENSOR_CONFIG_STRUCT *cfg)
{
	const struct xc_mode *m = xc_mode_of(s);

	si->SensorClockPolarity = SENSOR_CLOCK_POLARITY_LOW;
	si->SensorClockFallingPolarity = SENSOR_CLOCK_POLARITY_LOW;
	si->SensorHsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	si->SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	si->SensorInterruptDelayLines = 4;
	si->SensorResetActiveHigh = FALSE;
	si->SensorResetDelayCount = 5;
	si->SensroInterfaceType = xc_info.iface;
	si->MIPIsensorType = xc_info.mipi_type;
	si->SettleDelayMode = xc_info.settle_mode;
	si->SensorOutputDataFormat = xc_info.format;
	si->CaptureDelayFrame = xc_info.cap_delay;
	si->PreviewDelayFrame = xc_info.pre_delay;
	si->VideoDelayFrame = xc_info.video_delay;
	si->HighSpeedVideoDelayFrame = xc_info.hs_delay;
	si->SlimVideoDelayFrame = xc_info.slim_delay;
	si->SensorMasterClockSwitch = 0;
	si->SensorDrivingCurrent = xc_info.drive;
	si->AEShutDelayFrame = xc_info.ae_shut_delay;
	si->AESensorGainDelayFrame = xc_info.ae_gain_delay;
	si->AEISPGainDelayFrame = xc_info.ae_isp_delay;
	si->IHDR_Support = 0;
	si->IHDR_LE_FirstLine = 0;
	si->SensorModeNum = xc_info.mode_num;
	si->SensorMIPILaneNumber = xc_info.lanes;
	si->SensorClockFreq = xc_info.mclk;
	si->SensorClockDividCount = 3;
	si->SensorClockRisingCount = 0;
	si->SensorClockFallingCount = 2;
	si->SensorPixelClockCount = 3;
	si->SensorDataLatchCount = 2;
	si->MIPIDataLowPwr2HighSpeedTermDelayCount = 0;
	si->MIPICLKLowPwr2HighSpeedTermDelayCount = 0;
	si->SensorWidthSampling = 0;
	si->SensorHightSampling = 0;
	si->SensorPacketECCOrder = 1;
	si->SensorGrabStartX = 0;
	si->SensorGrabStartY = 0;
	si->MIPIDataLowPwr2HighSpeedSettleDelayCount = m->settle;
	return ERROR_NONE;
}

static kal_uint32 xc_control(enum MSDK_SCENARIO_ID_ENUM s,
	MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *w, MSDK_SENSOR_CONFIG_STRUCT *cfg)
{
	switch (s) {
	case MSDK_SCENARIO_ID_CAMERA_PREVIEW:
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG:
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW:
	case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO:
	case MSDK_SCENARIO_ID_SLIM_VIDEO:
		break;
	default:
		s = MSDK_SCENARIO_ID_CAMERA_PREVIEW;
	}
	xc_load_mode(s);
	xc_mode_apply(s);
	return ERROR_NONE;
}

static kal_uint32 xc_feature_control(MSDK_SENSOR_FEATURE_ENUM id,
	UINT8 *para, UINT32 *len)
{
	UINT16 *p16 = (UINT16 *)para;
	UINT32 *p32 = (UINT32 *)para;
	unsigned long long *d = (unsigned long long *)para;
	MSDK_SENSOR_REG_INFO_STRUCT *reg = (MSDK_SENSOR_REG_INFO_STRUCT *)para;
	const struct xc_mode *m;

	if (!para)
		return ERROR_NONE;
	switch (id) {
	case SENSOR_FEATURE_GET_PERIOD:
		p16[0] = xc.line_length;
		p16[1] = xc.frame_length;
		*len = 4;
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ:
		*p32 = xc.pclk;
		*len = 4;
		break;
	case SENSOR_FEATURE_SET_ESHUTTER:
		xc_set_shutter((u32)*d);
		break;
	case SENSOR_FEATURE_SET_GAIN:
		xc.gain = (u16)*d;
		xc_set_gain_reg(xc.gain);
		break;
	case SENSOR_FEATURE_SET_REGISTER:
		xc_wr8(reg->RegAddr, reg->RegData);
		break;
	case SENSOR_FEATURE_GET_REGISTER:
		reg->RegData = xc_rd8(reg->RegAddr);
		break;
	case SENSOR_FEATURE_GET_LENS_DRIVER_ID:
		*p32 = LENS_DRIVER_ID_DO_NOT_CARE;
		*len = 4;
		break;
	case SENSOR_FEATURE_CHECK_SENSOR_ID:
		*p32 = xc_find_id();
		break;
	case SENSOR_FEATURE_SET_AUTO_FLICKER_MODE:
		xc.autoflicker = p16[0] ? true : false;
		break;
	case SENSOR_FEATURE_SET_MAX_FRAME_RATE_BY_SCENARIO:
		xc_set_max_fps((enum MSDK_SCENARIO_ID_ENUM)d[0], (u32)d[1]);
		break;
	case SENSOR_FEATURE_GET_DEFAULT_FRAME_RATE_BY_SCENARIO:
		if (d[1])
			*(MUINT32 *)(uintptr_t)d[1] =
				xc_mode_of((enum MSDK_SCENARIO_ID_ENUM)d[0])->max_fps;
		break;
	case SENSOR_FEATURE_SET_TEST_PATTERN:
		xc_test_pattern(*d ? 1 : 0);
		break;
	case SENSOR_FEATURE_GET_TEST_PATTERN_CHECKSUM_VALUE:
		*p32 = xc_info.checksum;
		*len = 4;
		break;
	case SENSOR_FEATURE_SET_FRAMERATE:
		xc.current_fps = *p32;
		break;
	case SENSOR_FEATURE_GET_CROP_INFO:
		if (d[1])
			memcpy((void *)(uintptr_t)d[1],
				&xc_winsize[xc_win_idx((enum MSDK_SCENARIO_ID_ENUM)*p32)],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
		break;
	case SENSOR_FEATURE_GET_MIPI_PIXEL_RATE:
		m = xc_mode_of((enum MSDK_SCENARIO_ID_ENUM)d[0]);
		if (d[1])
			*(MUINT32 *)(uintptr_t)d[1] = m->mipi_pixel_rate;
		break;
	case SENSOR_FEATURE_GET_PIXEL_RATE:
		m = xc_mode_of((enum MSDK_SCENARIO_ID_ENUM)d[0]);
		if (d[1])
			*(MUINT32 *)(uintptr_t)d[1] =
				(m->pclk / (m->linelength - 80)) * m->grab_w;
		break;
	case SENSOR_FEATURE_SET_STREAMING_SUSPEND:
		xc_stream(0);
		break;
	case SENSOR_FEATURE_SET_STREAMING_RESUME:
		if (*d)
			xc_set_shutter((u32)*d);
		xc_stream(1);
		break;
	default:
		break;
	}
	return ERROR_NONE;
}

static struct SENSOR_FUNCTION_STRUCT xc_func = {
	xc_open, xc_get_info, xc_get_resolution,
	xc_feature_control, xc_control, xc_close
};