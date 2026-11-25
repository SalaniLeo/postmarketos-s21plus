// SPDX-License-Identifier: GPL-2.0
/* Standard torch LED interface using the shipped Samsung driver's API.
 * No direct register access, camera stack, flashing, or power-domain changes.
 * Restrict current to 20/40/60mA; start off and force off at removal.
 */
#include <linux/module.h>
#include <linux/leds.h>
#include <linux/leds-s2mpb02.h>

static int torch_set(struct led_classdev *led, enum led_brightness level)
{
    (void)led;
    if (level > 3)
        return -EINVAL;
    return s2mpb02_led_en(S2MPB02_TORCH_LED_1, level,
                          S2MPB02_LED_TURN_WAY_GPIO);
}

static struct led_classdev torch_led = {
    .name = "s21plus:white:torch",
    .max_brightness = 3,
    .brightness = LED_OFF,
    .brightness_set_blocking = torch_set,
    .flags = LED_CORE_SUSPENDRESUME,
};

static int __init t2s_torch_init(void)
{
    /* The dependency is already probed; leave the hardware off on registration. */
    return led_classdev_register(NULL, &torch_led);
}

static void __exit t2s_torch_exit(void)
{
    led_classdev_unregister(&torch_led);
    s2mpb02_led_en(S2MPB02_TORCH_LED_1, LED_OFF,
                    S2MPB02_LED_TURN_WAY_GPIO);
}

module_init(t2s_torch_init);
module_exit(t2s_torch_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("S21+ standard torch LED adapter (20-60mA)");
MODULE_SOFTDEP("pre: leds-s2mpb02");
