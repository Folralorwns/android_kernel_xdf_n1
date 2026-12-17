/* XDF-N1 shared imgsensor core. The including file defines the
 * per-sensor parameters (XC_*), the mode tables and the hooks:
 *   xc_info, xc_winsize[5], xc_set_gain_reg(), xc_test_pattern(),
 *   xc_mode_apply(mode), xc_stream(enable)
 * Values were taken from the stock 4.14.141 kernel by emulation.
 */
#include <linux/delay.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include "kd_camera_typedef.h"
#include "kd_imgsensor.h"
#include "kd_imgsensor_define.h"
#include "kd_imgsensor_errcode.h"

extern int iReadRegI2C(u8 *a_pSendData, u16 a_sizeSendData,
	u8 *a_pRecvData, u16 a_sizeRecvData, u16 i2cId);
extern int iWriteRegI2C(u8 *a_pSendData, u16 a_sizeSendData, u16 i2cId);

struct xdf_reg { u16 addr; u16 val; u8 len; };

struct xc_mode {
	u32 pclk, linelength, framelength;
	u16 grab_w, grab_h;
	u32 mipi_pixel_rate;
	u8 settle;
	u16 max_fps;
};

struct xc_info_t {
	u32 sensor_id, checksum;
	struct xc_mode pre, cap, video, hs, slim;
	u8 ae_shut_delay, ae_gain_delay, ae_isp_delay;
	u8 mode_num;
	u8 cap_delay, pre_delay, video_delay, hs_delay, slim_delay;
	u8 margin;
	u32 min_shutter, max_frame_length;
	u8 drive, iface, mipi_type, settle_mode, format, mclk, lanes;
	u8 i2c_addr[5];
};

static u32 xc_read_id(void);
static void xc_init(void);
static void xc_set_gain_reg(u16 gain);
static void xc_test_pattern(int on);
static void xc_mode_apply(enum MSDK_SCENARIO_ID_ENUM s);
static void xc_stream(int on);