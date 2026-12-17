/* XDF: stock 2.2.8 display power flow (reverse-engineered from bootwork/kernel.elf).
 * Bridge op tables come from a stateful Unicorn run of the stock code. */
#include "xdf_stock_seq.h"
#include "xdf_stock_resume_seq.h"
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#define XDF_DYN_MAX 4096
static struct xdf_op xdf_dyn_ops[XDF_DYN_MAX];
static unsigned int xdf_dyn_n;
static int xdf_use_dyn = 1;
module_param(xdf_use_dyn, int, 0644);
static ssize_t xdf_seq_write(struct file *f, const char __user *ub,
			     size_t cnt, loff_t *pos)
{
	size_t max = sizeof(xdf_dyn_ops);
	if (*pos == 0)
		xdf_dyn_n = 0;
	if (*pos >= max || cnt > max - *pos)
		return -ENOSPC;
	if (copy_from_user((u8 *)xdf_dyn_ops + *pos, ub, cnt))
		return -EFAULT;
	*pos += cnt;
	xdf_dyn_n = *pos / sizeof(struct xdf_op);
	return cnt;
}
static ssize_t xdf_seq_read(struct file *f, char __user *ub, size_t cnt,
			    loff_t *pos)
{
	char b[48];
	int n = scnprintf(b, sizeof(b), "%u ops (rec %zu B)\n", xdf_dyn_n,
			  sizeof(struct xdf_op));
	return simple_read_from_buffer(ub, cnt, pos, b, n);
}
static const struct file_operations xdf_seq_fops = {
	.write = xdf_seq_write,
	.read = xdf_seq_read,
};
static int __init xdf_seq_proc_init(void)
{
	proc_create("xdf_seq", 0666, NULL, &xdf_seq_fops);
	return 0;
}
late_initcall(xdf_seq_proc_init);
static bool xdf_bridge_on = true;	/* LK leaves panel + bridge lit */
/* XDF-MODE: 0 = noop (rails/bridge/panel untouched)
 *           1 = noop + bridge re-init (stock seq, no GPIO) after video starts
 *           9 = full stock flow (power cycle + RST + seq, synchronous) */
static int xdf_resume_mode = 9;
module_param(xdf_resume_mode, int, 0644);
static int xdf_late_ms = 300;
module_param(xdf_late_ms, int, 0644);
static int xdf_tp_reset = 1;
module_param(xdf_tp_reset, int, 0644);
static int xdf_i2c_retry = 3;
module_param(xdf_i2c_retry, int, 0644);
/* XDF: mode-9 panel RST timing (ms). Stock LK lcm_init @5602df6c:
 * RST=1, 10ms, RST=0, 20ms, RST=1, 110ms, then it6112 init. */
static int xdf_rst_hi_ms = 10;
module_param(xdf_rst_hi_ms, int, 0644);
static int xdf_rst_lo_ms = 20;
module_param(xdf_rst_lo_ms, int, 0644);
static int xdf_rst_wait_ms = 110;
module_param(xdf_rst_wait_ms, int, 0644);
static int xdf_rdlog;
module_param(xdf_rdlog, int, 0644);
static int xdf_hs_before = 1;
module_param(xdf_hs_before, int, 0644);
static int xdf_init_twice;
module_param(xdf_init_twice, int, 0644);
static int xdf_lp11_first;
module_param(xdf_lp11_first, int, 0644);
static int xdf_keep_bridge;
module_param(xdf_keep_bridge, int, 0644);
/* first op matching (op, addr, reg); n if none */
static unsigned int xdf_find_op(const struct xdf_op *o, unsigned int n,
				u8 op, u8 addr, u8 reg)
{
	unsigned int i;

	for (i = 0; i < n; i++)
		if (o[i].op == op && o[i].addr == addr && o[i].d[0] == reg)
			break;
	return i;
}
/* XDF: echo N > .../parameters/xdf_dump prints all 0x56/0x5e regs
 * tagged "dumpN" ([XDF-REG] lines) for good/bad screen comparison. */
static int xdf_dump;
static int xdf_dump_set(const char *val, const struct kernel_param *kp)
{
	int ret = param_set_int(val, kp);
	char tag[16];

	if (ret)
		return ret;
	snprintf(tag, sizeof(tag), "dump%d", xdf_dump);
	xdf_read_all(xdf_cur_regs);
	xdf_print_regs(tag, xdf_cur_regs);
	return 0;
}
static const struct kernel_param_ops xdf_dump_ops = {
	.set = xdf_dump_set,
	.get = param_get_int,
};
module_param_cb(xdf_dump, &xdf_dump_ops, &xdf_dump, 0644);

/* XDF: live experiments. xdf_act: 1 = boot replay (1766 ops),
 * 2 = stock seq init (1112 ops), 3 = HS clk + boot replay.
 * xdf_wr: "AA RR VV" (hex) single i2c write on bus 3. */
static int lcm_it6112_replay(void);
static int xdf_run_ops(const char *tag, const struct xdf_op *ops, unsigned int n);
static int xdf_act;
static int xdf_act_set(const char *val, const struct kernel_param *kp)
{
	int ret = param_set_int(val, kp);

	if (ret)
		return ret;
	pr_err("[XDF-ACT] %d start\n", xdf_act);
	if (xdf_act == 3)
		DSI_clk_HS_mode(14, NULL, 1);
	if (xdf_act == 1 || xdf_act == 3)
		ret = lcm_it6112_replay();
	else if (xdf_act == 2)
		ret = xdf_run_ops("act_init", xdf_seq_init, ARRAY_SIZE(xdf_seq_init));
	pr_err("[XDF-ACT] %d done ret %d\n", xdf_act, ret);
	return 0;
}
static const struct kernel_param_ops xdf_act_ops = {
	.set = xdf_act_set,
	.get = param_get_int,
};
module_param_cb(xdf_act, &xdf_act_ops, &xdf_act, 0644);

static int xdf_wr_set(const char *val, const struct kernel_param *kp)
{
	unsigned int a, r, v;
	u8 buf[2];
	struct i2c_adapter *adap;
	struct i2c_msg m = { .len = 2, .buf = buf };
	int ret;

	if (sscanf(val, "%x %x %x", &a, &r, &v) != 3)
		return -EINVAL;
	adap = i2c_get_adapter(3);
	if (!adap)
		return -ENODEV;
	m.addr = a;
	buf[0] = r;
	buf[1] = v;
	ret = i2c_transfer(adap, &m, 1);
	i2c_put_adapter(adap);
	pr_err("[XDF-WR] %02x:%02x=%02x ret %d\n", a, r, v, ret);
	return 0;
}
static const struct kernel_param_ops xdf_wr_ops = {
	.set = xdf_wr_set,
	.get = NULL,
};
module_param_cb(xdf_wr, &xdf_wr_ops, NULL, 0200);
extern void tpd_gpio_output(int pin, int level);
static int xdf_run_ops(const char *tag, const struct xdf_op *ops, unsigned int n)
{
	struct i2c_adapter *adap = i2c_get_adapter(3);
	unsigned int i, fail = 0;

	if (!adap) {
		pr_err("[XDF-STOCK] %s: no i2c3\n", tag);
		return -ENODEV;
	}
	for (i = 0; i < n; i++) {
		const struct xdf_op *o = &ops[i];
		u8 wb[8], rb[8];
		struct i2c_msg m[2] = {
			{ .addr = o->addr, .len = o->len, .buf = wb },
			{ .addr = o->addr, .flags = I2C_M_RD, .len = o->len, .buf = rb },
		};

		if (o->op == 2) {
			if (o->us >= 1000)
				MDELAY(o->us / 1000);
			if (o->us % 1000)
				UDELAY(o->us % 1000);
			continue;
		}
		memcpy(wb, o->d, sizeof(wb));
		{
			int t, ok = 0, want = (o->op == 1) ? 2 : 1;
			/* XDF: reg 0x05 on 0x56 is the IT6112 soft-reset register;
			 * the chip resets mid-transfer and NACKs (stock sees the
			 * same). Retrying re-resets the bridge, so send it once. */
			int tries = (o->op == 0 && o->addr == 0x56 &&
				     o->d[0] == 0x05) ? 1 : xdf_i2c_retry;

			if (o->op == 1)
				m[0].len = 1;
			for (t = 0; t < tries && !ok; t++) {
				if (t)
					MDELAY(2);
				ok = (i2c_transfer(adap, m, want) == want);
			}
			if (ok && o->op == 1 && xdf_rdlog)
				pr_err("[XDF-RD] %s %u %02x:%02x=%02x\n", tag, i,
				       o->addr, o->d[0], rb[0]);
			if (!ok) {
				fail++;
				pr_err("[XDF-STOCK] %s: op %u addr 0x%02x reg 0x%02x FAILED\n",
				       tag, i, o->addr, o->d[0]);
			} else if (t > 1) {
				pr_err("[XDF-STOCK] %s: op %u addr 0x%02x reg 0x%02x ok after %d tries\n",
				       tag, i, o->addr, o->d[0], t);
			}
		}
	}
	i2c_put_adapter(adap);
	pr_err("[XDF-STOCK] %s: %u ops, %u i2c failures\n", tag, n, fail);
	return fail ? -EIO : 0;
}

/* Stock primary_display_suspend calls it6112_mipi_power_off before the DSI
 * path stops: DCS display-off/sleep-in through the bridge, then bridge off. */
void xdf_lcm_pre_suspend(void)
{
	if (xdf_resume_mode != 9 || !xdf_bridge_on)
		return;
	{
		unsigned int n = ARRAY_SIZE(xdf_seq_power_off);

		if (xdf_keep_bridge & 1)
			n = xdf_find_op(xdf_seq_power_off, n, 1, 0x56, 0x05);
		pr_err("[XDF-STOCK] power_off keep=%d ops %u\n", xdf_keep_bridge, n);
		xdf_run_ops("power_off", xdf_seq_power_off, n);
	}
	xdf_bridge_on = false;
}

/* Stock lcm_suspend (hra_g128 @87a426c). DT: gpio_lcm_pwr_en=164 (EXT_PWR),
 * gpio_lcm_rst=45 (RST), lcm_vdd_gpio=174 (DVDD); gpio_lcm_pwr=177 (AVDD)
 * stays on. gpiochip base 320. */
static void xdf_mode_late_fn(struct work_struct *w)
{
	pr_err("[XDF-MODE] late bridge re-init (mode %d)\n", xdf_resume_mode);
	xdf_run_ops("late_init", xdf_seq_init, ARRAY_SIZE(xdf_seq_init));
	/* XDF: the bridge re-init leaves HX83102J sending all-zero /
	 * bad-checksum frames; a RST pulse (same as "reset,2" in
	 * /proc/android_touch/debug) brings it back. Pin 0 = TP RST. */
	if (xdf_tp_reset) {
		tpd_gpio_output(0, 0);
		MDELAY(5);
		tpd_gpio_output(0, 1);
		MDELAY(5);
		pr_err("[XDF-MODE] touch RST pulsed\n");
	}
}
static DECLARE_DELAYED_WORK(xdf_mode_late_work, xdf_mode_late_fn);

static void xdf_stock_suspend(void)
{
	cancel_delayed_work_sync(&xdf_mode_late_work);
	if (xdf_resume_mode != 9) {
		pr_err("[XDF-MODE] suspend mode %d: rails kept\n", xdf_resume_mode);
		return;
	}
	xdf_lcm_pre_suspend();	/* in case the display path did not call it */
	MDELAY(5);
	lcm_set_gpio_output(LCM_GPIO_EXT_PWR, GPIO_OUT_ZERO);
	MDELAY(10);
	lcm_set_gpio_output(LCM_GPIO_RST, GPIO_OUT_ZERO);
	MDELAY(10);
	display_bias_disable();
	MDELAY(50);
	if (!(xdf_keep_bridge & 2))
		lcm_set_gpio_output(LCM_GPIO_DVDD, GPIO_OUT_ZERO);
	MDELAY(50);
	pr_err("[XDF-STOCK] suspend done\n");
}

/* Stock lcm_resume == lcm_init (@87a3cec), run synchronously. */
static void xdf_stock_resume(void)
{
	if (xdf_resume_mode != 9) {
		pr_err("[XDF-MODE] resume mode %d late %dms\n",
		       xdf_resume_mode, xdf_late_ms);
		display_bias_enable();
		if (xdf_resume_mode == 1)
			schedule_delayed_work(&xdf_mode_late_work,
					      msecs_to_jiffies(xdf_late_ms));
		return;
	}
	pr_err("[XDF-STOCK] resume enter hs=%d twice=%d\n", xdf_hs_before,
	       xdf_init_twice);
	if (xdf_hs_before)
		DSI_clk_HS_mode(14, NULL, 1);
	MDELAY(20);
	lcm_set_gpio_output(LCM_GPIO_AVDD, GPIO_OUT_ONE);
	MDELAY(10);
	lcm_set_gpio_output(LCM_GPIO_DVDD, GPIO_OUT_ONE);
	MDELAY(10);
	display_bias_enable();
	MDELAY(20);
	lcm_set_gpio_output(LCM_GPIO_EXT_PWR, GPIO_OUT_ONE);
	MDELAY(10);
	{
		const struct xdf_op *ops = xdf_seq_stock;
		unsigned int n = ARRAY_SIZE(xdf_seq_stock), sp = 0;
		const char *tag = "stock_init";

		if (xdf_use_dyn && xdf_dyn_n) {
			ops = xdf_dyn_ops;
			n = xdf_dyn_n;
			tag = "dyn_init";
		}
		if (xdf_lp11_first) {
			sp = xdf_find_op(ops, n, 0, 0x56, 0x3d);
			if (sp == n)
				sp = 0;
			lcm_set_gpio_output(LCM_GPIO_RST, GPIO_OUT_ZERO);
			pr_err("[XDF-STOCK] lp11_first: bridge_pre %u ops, RST low\n", sp);
			xdf_run_ops("bridge_pre", ops, sp);
		}
		lcm_set_gpio_output(LCM_GPIO_RST, GPIO_OUT_ONE);
		MDELAY(xdf_rst_hi_ms);
		lcm_set_gpio_output(LCM_GPIO_RST, GPIO_OUT_ZERO);
		MDELAY(xdf_rst_lo_ms);
		lcm_set_gpio_output(LCM_GPIO_RST, GPIO_OUT_ONE);
		MDELAY(xdf_rst_wait_ms);
		pr_err("[XDF-STOCK] RST %d/%d/%d ms\n", xdf_rst_hi_ms,
		       xdf_rst_lo_ms, xdf_rst_wait_ms);
		xdf_run_ops(tag, ops + sp, n - sp);
	}
	if (xdf_init_twice)
		xdf_run_ops("it6112_init2", xdf_seq_init, ARRAY_SIZE(xdf_seq_init));
	xdf_bridge_on = true;
	pr_err("[XDF-STOCK] resume done\n");
}
