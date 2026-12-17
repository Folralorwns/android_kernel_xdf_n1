// SPDX-License-Identifier: GPL-2.0
/* XDF-N1 cover hall switch: GPIO0, closed -> KEY_SLEEP, open -> KEY_WAKEUP */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/gpio.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/pm_wakeup.h>
#include <linux/delay.h>

/* stock hall_switch: raw 1 -> "open" + KEY_WAKEUP, raw 0 -> "close" + KEY_SLEEP */
static int closed_level;
module_param(closed_level, int, 0644);

static struct input_dev *xh_input;
static int xh_gpio = -1;
static int xh_last = -1;
static struct wakeup_source *xh_ws;

static void xh_report(int closed)
{
	unsigned int code = closed ? KEY_SLEEP : KEY_WAKEUP;

	input_report_key(xh_input, code, 1);
	input_sync(xh_input);
	input_report_key(xh_input, code, 0);
	input_sync(xh_input);
	pr_info("[XDF] hall %s\n", closed ? "closed" : "open");
}

static irqreturn_t xh_irq(int irq, void *data)
{
	int v, closed;

	__pm_wakeup_event(xh_ws, 500);
	msleep(20);
	v = gpio_get_value(xh_gpio);
	closed = (v == closed_level);
	if (closed != xh_last) {
		xh_last = closed;
		xh_report(closed);
	}
	return IRQ_HANDLED;
}

static int xh_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	int irq, ret;

	xh_gpio = of_get_named_gpio(np, "eint-gpio", 0);
	if (!gpio_is_valid(xh_gpio))
		return -ENODEV;
	ret = devm_gpio_request_one(&pdev->dev, xh_gpio, GPIOF_IN, "xdf_hall");
	if (ret)
		return ret;
	irq = gpio_to_irq(xh_gpio);
	if (irq <= 0)
		irq = irq_of_parse_and_map(np, 0);
	if (irq <= 0)
		return -ENODEV;

	xh_input = devm_input_allocate_device(&pdev->dev);
	if (!xh_input)
		return -ENOMEM;
	xh_input->name = "hall_switch";
	input_set_capability(xh_input, EV_KEY, KEY_SLEEP);
	input_set_capability(xh_input, EV_KEY, KEY_WAKEUP);
	ret = input_register_device(xh_input);
	if (ret)
		return ret;

	xh_ws = wakeup_source_register(NULL, "xdf_hall");
	xh_last = (gpio_get_value(xh_gpio) == closed_level);
	ret = devm_request_threaded_irq(&pdev->dev, irq, NULL, xh_irq,
		IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
		"xdf_hall", NULL);
	if (ret)
		return ret;
	enable_irq_wake(irq);
	device_init_wakeup(&pdev->dev, true);
	pr_info("[XDF] hall gpio=%d irq=%d closed=%d\n", xh_gpio, irq, xh_last);
	return 0;
}

static const struct of_device_id xh_of[] = {
	{ .compatible = "mediatek,hall_switch" },
	{ }
};

static struct platform_driver xh_drv = {
	.probe = xh_probe,
	.driver = { .name = "xdf_hall", .of_match_table = xh_of },
};
module_platform_driver(xh_drv);
MODULE_LICENSE("GPL");