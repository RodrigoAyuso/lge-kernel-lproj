/*
 * LGE RT8966 LCD backlight driver
 *
 * The chip hangs off the modem side and is driven through proc_comm. The light
 * is only on while the panel is on and a brightness other than 0 is requested,
 * whichever comes first: lighting the panel up while it is still being reset
 * shows whatever is in its memory.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>

#include <mach/lge/lge_proc_comm.h>

#define LEDS_BACKLIGHT_NAME	"lcd-backlight"

/* 20mA. LG went down from 25mA (5) because of overheating */
#define RT8966_CURRENT		4

/* The chip counts backwards: 0 is the brightest level, 31 the dimmest one */
#define RT8966_LEVEL_MAX	0
#define RT8966_LEVEL_MIN	31
#define RT8966_LEVEL_UNKNOWN	-1

/* LG's curve for this panel, indexed by (brightness + 1) / 8 */
static const unsigned char rt8966_levels[] = {
	31, 30, 30, 30, 30, 30, 30, 30,
	30, 29, 29, 28, 28, 27, 26, 25,
	23, 22, 21, 21, 19, 18, 17, 16,
	14, 13, 12, 11,  9,  7,  4,  2,
};

static DEFINE_MUTEX(rt8966_lock);

/* The bootloader hands over with the panel and the light on */
static bool panel_on = true;
static bool light_on = true;
static bool light_wanted = true;
static int wanted_level = RT8966_LEVEL_UNKNOWN;
static int current_level = RT8966_LEVEL_UNKNOWN;

static int rt8966_brightness_to_level(int value)
{
	if (value >= LED_FULL)
		return RT8966_LEVEL_MAX;
	if (value <= 10)
		return RT8966_LEVEL_MIN;

	return rt8966_levels[(value + 1) / 8];
}

/* Called with rt8966_lock held */
static void rt8966_update(void)
{
	bool on = panel_on && light_wanted;

	if (on != light_on) {
		if (lge_rt8966a_backlight_control(on))
			return;
		light_on = on;
		/* Always send the level again after turning the chip on */
		current_level = RT8966_LEVEL_UNKNOWN;
	}

	if (on && wanted_level != current_level) {
		if (!lge_rt8966a_backlight_set_level(RT8966_CURRENT,
						     wanted_level))
			current_level = wanted_level;
	}
}

/*
 * Called by the panel driver: with true once the panel has something valid to
 * show, with false before it is turned off.
 */
void lge_rt8966_set_panel_state(bool on)
{
	mutex_lock(&rt8966_lock);
	panel_on = on;
	rt8966_update();
	mutex_unlock(&rt8966_lock);
}
EXPORT_SYMBOL(lge_rt8966_set_panel_state);

static void rt8966_brightness_set(struct led_classdev *led_cdev,
				  enum led_brightness value)
{
	mutex_lock(&rt8966_lock);
	light_wanted = value != LED_OFF;
	if (light_wanted)
		wanted_level = rt8966_brightness_to_level(value);
	rt8966_update();
	mutex_unlock(&rt8966_lock);
}

static struct led_classdev rt8966_led_dev = {
	.name = LEDS_BACKLIGHT_NAME,
	.brightness_set = rt8966_brightness_set,
};

/* Do not show the panel being cut off on reboot and power off */
static int rt8966_reboot_notify(struct notifier_block *this,
				unsigned long event, void *cmd)
{
	if (event == SYS_RESTART || event == SYS_POWER_OFF)
		lge_rt8966_set_panel_state(false);

	return NOTIFY_DONE;
}

static struct notifier_block rt8966_reboot_nb = {
	.notifier_call = rt8966_reboot_notify,
};

static int __devinit rt8966_probe(struct platform_device *pdev)
{
	int rc;

	rc = led_classdev_register(&pdev->dev, &rt8966_led_dev);
	if (rc)
		return rc;

	register_reboot_notifier(&rt8966_reboot_nb);

	return 0;
}

static int __devexit rt8966_remove(struct platform_device *pdev)
{
	unregister_reboot_notifier(&rt8966_reboot_nb);
	led_classdev_unregister(&rt8966_led_dev);

	return 0;
}

static struct platform_driver rt8966_driver = {
	.probe		= rt8966_probe,
	.remove		= __devexit_p(rt8966_remove),
	.driver		= {
		.name	= "rt8966-bl",
		.owner	= THIS_MODULE,
	},
};

static int __init rt8966_init(void)
{
	return platform_driver_register(&rt8966_driver);
}

static void __exit rt8966_exit(void)
{
	platform_driver_unregister(&rt8966_driver);
}

module_init(rt8966_init);
module_exit(rt8966_exit);

MODULE_DESCRIPTION("LGE RT8966 LCD backlight driver");
MODULE_LICENSE("GPL");
