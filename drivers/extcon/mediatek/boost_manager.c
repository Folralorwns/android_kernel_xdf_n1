/*
 * Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/debugfs.h>
#include <linux/irq.h>
#include <linux/kernel.h>
#include <linux/of_device.h>
#include <linux/module.h>
#include <linux/pinctrl/consumer.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>

#if CONFIG_MTK_GAUGE_VERSION == 30
#include <mtk_gauge_time_service.h>
#include <mt-plat/charger_class.h>
#include <linux/alarmtimer.h>
#endif

struct usbotg_boost {
	struct platform_device *pdev;
	struct charger_device *primary_charger;
#if CONFIG_MTK_GAUGE_VERSION == 30
	struct alarm otg_timer;
	struct timespec endtime;
	struct workqueue_struct *boost_workq;
	struct work_struct kick_work;
	unsigned int polling_interval;
	bool polling_enabled;
#endif
};
static struct usbotg_boost *g_info;

static struct pinctrl *drvvbus;
static struct pinctrl_state *drvvbus_high;
static struct pinctrl_state *drvvbus_low;

#if CONFIG_MTK_GAUGE_VERSION == 30
static void usbotg_alarm_start_timer(struct usbotg_boost *info)
{
	struct timespec time, time_now;
	ktime_t ktime;

	get_monotonic_boottime(&time_now);
	time.tv_sec = info->polling_interval;
	time.tv_nsec = 0;
	info->endtime = timespec_add(time_now, time);

	ktime = ktime_set(info->endtime.tv_sec, info->endtime.tv_nsec);

	pr_info("%s: alarm timer start\n", __func__);
	alarm_start(&info->otg_timer, ktime);
}

static void enable_boost_polling(bool poll_en)
{
	if (g_info) {
		if (poll_en) {
			usbotg_alarm_start_timer(g_info);
			g_info->polling_enabled = true;
		} else {
			g_info->polling_enabled = false;
			alarm_try_to_cancel(&g_info->otg_timer);
		}
	}
}

static void usbotg_boost_kick_work(struct work_struct *work)
{
	struct usbotg_boost *usb_boost_manager =
		container_of(work, struct usbotg_boost, kick_work);

	pr_info("%s\n", __func__);

	charger_dev_kick_wdt(usb_boost_manager->primary_charger);

	if (usb_boost_manager->polling_enabled == true)
		usbotg_alarm_start_timer(usb_boost_manager);
}

static enum alarmtimer_restart
	usbotg_alarm_timer_func(struct alarm *alarm, ktime_t now)
{
	struct usbotg_boost *usb_boost_manager =
		container_of(alarm, struct usbotg_boost, otg_timer);

	queue_work(usb_boost_manager->boost_workq,
		&usb_boost_manager->kick_work);

	return ALARMTIMER_NORESTART;
}
#endif


/* XDF: stock lcm_gpio_dts_docking logic (from 4.14.141 usb_otg_set_vbus).
 * Pins (pinctrl base 320): docking_det=GPIO2 (usb_det_reverse=1),
 * type_c_det=GPIO1, otg_ldo_en=GPIO158 (pogo keyboard 5V), drvvbus=GPIO42.
 */
#include <linux/gpio.h>
#define XDF_GPIO(n)		(320 + (n))
#define XDF_GPIO_DOCK_DET	XDF_GPIO(2)
#define XDF_GPIO_TYPEC_DET	XDF_GPIO(1)
#define XDF_GPIO_OTG_LDO	XDF_GPIO(158)
#define XDF_GPIO_DRVVBUS	XDF_GPIO(42)
static void xdf_gpio_out(unsigned int gpio, int val)
{
	gpiod_set_raw_value(gpio_to_desc(gpio), val);
}
static int xdf_docking_status(void)
{
	/* usb_det_reverse = 1: docked when the raw level is 0 */
	return gpiod_get_raw_value(gpio_to_desc(XDF_GPIO_DOCK_DET)) == 0;
}
static int xdf_typec_status(void)
{
	return gpiod_get_raw_value(gpio_to_desc(XDF_GPIO_TYPEC_DET)) == 0;
}
int usb_otg_set_vbus(int is_on)
{
	if (!IS_ERR(drvvbus)) {
		if (is_on)
			pinctrl_select_state(drvvbus, drvvbus_high);
		else
			pinctrl_select_state(drvvbus, drvvbus_low);

		return 0;
	}

	if (!g_info)
		return -1;

#if CONFIG_MTK_GAUGE_VERSION == 30
	pr_info("[XDF] otg vbus=%d dock=%d typec=%d\n", is_on,
		xdf_docking_status(), xdf_typec_status());
	if (is_on && !xdf_docking_status()) {
		/* pogo keyboard: power it from the OTG LDO */
		xdf_gpio_out(XDF_GPIO_OTG_LDO, 1);
		xdf_gpio_out(XDF_GPIO_DRVVBUS, 1);
		if (xdf_typec_status()) {
			charger_dev_enable_otg(g_info->primary_charger, true);
			charger_dev_set_boost_current_limit(
				g_info->primary_charger, 1500000);
		} else {
			charger_dev_enable_otg(g_info->primary_charger, false);
		}
		charger_dev_kick_wdt(g_info->primary_charger);
		enable_boost_polling(true);
	} else if (is_on) {
		xdf_gpio_out(XDF_GPIO_DRVVBUS, 1);
		charger_dev_enable_otg(g_info->primary_charger, true);
		charger_dev_set_boost_current_limit(g_info->primary_charger,
			1500000);
		charger_dev_kick_wdt(g_info->primary_charger);
		enable_boost_polling(true);
	} else {
		xdf_gpio_out(XDF_GPIO_DRVVBUS, 0);
		xdf_gpio_out(XDF_GPIO_OTG_LDO, 0);
		charger_dev_enable_otg(g_info->primary_charger, false);
		enable_boost_polling(false);
	}
#else
	if (is_on) {
		charger_dev_enable_otg(g_info->primary_charger, true);
		charger_dev_set_boost_current_limit(g_info->primary_charger,
			1500000);
	} else {
		charger_dev_enable_otg(primary_charger, false);
	}
#endif
	return 0;
}

static int usbotg_boost_probe(struct platform_device *pdev)
{
	struct usbotg_boost *info = NULL;
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;

	drvvbus = devm_pinctrl_get(dev);
	if (IS_ERR(drvvbus)) {
		pr_notice("Cannot find usb pinctrl!\n");
	} else {
		drvvbus_high = pinctrl_lookup_state(drvvbus, "drvvbus_high");
		if (IS_ERR(drvvbus_high)) {
			pr_notice("Cannot find usb pinctrl drvvbus_high\n");
			return -EINVAL;
		}
		drvvbus_low = pinctrl_lookup_state(drvvbus, "drvvbus_low");
		if (IS_ERR(drvvbus_low)) {
			pr_notice("Cannot find usb pinctrl drvvbus_low\n");
			return -EINVAL;
		}
		return 0;
	}

	info = devm_kzalloc(&pdev->dev, sizeof(struct usbotg_boost),
		GFP_KERNEL);
	if (!info)
		return -ENOMEM;

	platform_set_drvdata(pdev, info);
	info->pdev = pdev;
	info->primary_charger = get_charger_by_name("primary_chg");
	if (!info->primary_charger) {
		pr_info("%s: get primary charger device failed\n", __func__);
		return -ENODEV;
	}

#if CONFIG_MTK_GAUGE_VERSION == 30
	alarm_init(&info->otg_timer, ALARM_BOOTTIME,
		usbotg_alarm_timer_func);
	if (of_property_read_u32(node, "boost_period",
		(u32 *) &info->polling_interval))
		return -EINVAL;

	info->polling_interval = 30;
	info->boost_workq = create_singlethread_workqueue("boost_workq");
	INIT_WORK(&info->kick_work, usbotg_boost_kick_work);
#endif
	g_info = info;
	if (gpio_request(XDF_GPIO_OTG_LDO, "xdf_otg_ldo_en"))
		pr_info("[XDF] otg_ldo_en busy\n");
	gpio_direction_output(XDF_GPIO_OTG_LDO, 0);
	if (gpio_request(XDF_GPIO_DRVVBUS, "xdf_drvvbus"))
		pr_info("[XDF] drvvbus busy\n");
	gpio_direction_output(XDF_GPIO_DRVVBUS, 0);
	if (gpio_request(XDF_GPIO_DOCK_DET, "xdf_docking_det"))
		pr_info("[XDF] docking_det busy\n");
	gpio_direction_input(XDF_GPIO_DOCK_DET);
	return 0;
}

static int usbotg_boost_remove(struct platform_device *pdev)
{
	return 0;
}

static const struct of_device_id usb_boost_of_match[] = {
	{.compatible = "mediatek,usb_boost"},
	{},
};

MODULE_DEVICE_TABLE(of, usb_boost_of_match);
static struct platform_driver usb_boost_driver = {
	.remove = usbotg_boost_remove,
	.probe = usbotg_boost_probe,
	.driver = {
		   .name = "mediatek,usb_boost",
		   .of_match_table = usb_boost_of_match,
		   },
};

static int __init usb_boost_init(void)
{
	platform_driver_register(&usb_boost_driver);
	return 0;
}

late_initcall(usb_boost_init);

static void __exit usb_boost_init_cleanup(void)
{
}

module_exit(usb_boost_init_cleanup);



