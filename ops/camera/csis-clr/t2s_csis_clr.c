// SPDX-License-Identifier: GPL-2.0
/*
 * Debug helper: read / write-1-clear the CSIS WDMA0 common INT_SRC (stale DMA_ABORT_DONE).
 * echo 1 > /sys/module/t2s_csis_clr/parameters/poke   read and log INT_SRC, CMN_CTRL
 * echo 3 > ...                                         also clear pending INT_SRC bits
 * Only touch while the camera is open (CSIS power domain on), else SError.
 * echo 1 > .../parameters/rpmfix   clear the sticky runtime-PM error on *.is_sensor* devices
 *   (their first resume fails at module load: camif-wdma-module not probed yet). Camera closed.
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/pinctrl/consumer.h>

#define WDMA0_CTL	0x17099400UL
#define INT_SRC		0x08
#define CMN_CTRL	0x14

static void __iomem *ctl;

static int poke_set(const char *val, const struct kernel_param *kp)
{
	unsigned int v, src, cmn;

	if (kstrtouint(val, 0, &v))
		return -EINVAL;
	src = readl(ctl + INT_SRC);
	cmn = readl(ctl + CMN_CTRL);
	if (v & 2) {
		writel(src, ctl + INT_SRC);
		pr_info("t2s_csis_clr: INT_SRC 0x%08x -> 0x%08x CMN_CTRL 0x%08x\n",
			src, readl(ctl + INT_SRC), cmn);
	} else {
		pr_info("t2s_csis_clr: INT_SRC 0x%08x CMN_CTRL 0x%08x\n", src, cmn);
	}
	return 0;
}

static const struct kernel_param_ops poke_ops = { .set = poke_set };
module_param_cb(poke, &poke_ops, NULL, 0200);

static int fix_one(struct device *dev, void *data)
{
	if (!strstr(dev_name(dev), ".is_sensor"))
		return 0;
	pr_info("t2s_csis_clr: %s runtime_error %d status %d\n", dev_name(dev),
		dev->power.runtime_error, dev->power.runtime_status);
	if (dev->power.runtime_error)
		pr_info("t2s_csis_clr: %s set_suspended -> %d\n", dev_name(dev),
			pm_runtime_set_suspended(dev));
	return 0;
}

static int rpmfix_set(const char *val, const struct kernel_param *kp)
{
	return bus_for_each_dev(&platform_bus_type, NULL, NULL, fix_one);
}

static const struct kernel_param_ops rpmfix_ops = { .set = rpmfix_set };
module_param_cb(rpmfix, &rpmfix_ops, NULL, 0200);

/* echo 1/0 > .../rails: hold GW2 rails its VISION power table lacks (BUCK2, VDDIO_1.8V_CAM) */
static const char *const rail_names[] = { "S2MPB02_BUCK2", "VDDIO_1.8V_CAM" };
static struct regulator *rails[2];

static void rails_off(void)
{
	for (int i = 1; i >= 0; i--)
		if (!IS_ERR_OR_NULL(rails[i])) {
			regulator_disable(rails[i]);
			regulator_put(rails[i]);
			rails[i] = NULL;
		}
}

static int rails_set(const char *val, const struct kernel_param *kp)
{
	int i;

	if (val[0] != '1') {
		rails_off();
		pr_info("t2s_csis_clr: rails off\n");
		return 0;
	}
	for (i = 0; i < 2; i++) {
		if (rails[i])
			continue;
		rails[i] = regulator_get(NULL, rail_names[i]);
		if (IS_ERR(rails[i]) || regulator_enable(rails[i])) {
			pr_info("t2s_csis_clr: %s get/enable failed\n", rail_names[i]);
			if (!IS_ERR(rails[i]))
				regulator_put(rails[i]);
			rails[i] = NULL;
			rails_off();
			return -EIO;
		}
		usleep_range(1000, 2000);
	}
	pr_info("t2s_csis_clr: rails on\n");
	return 0;
}

static const struct kernel_param_ops rails_ops = { .set = rails_set };
module_param_cb(rails, &rails_ops, NULL, 0200);

/*
 * echo <bus> > .../i2con: select the "on_i2c" pinctrl state of that I2C controller, like fimc-is
 * is_i2c_pin_config() does for an actuator client. Needed for the front AF actuator (bus 5): the
 * driver skips it, then actuator init NACKs and the front sensor S_INPUT fails.
 */
static int i2con_set(const char *val, const struct kernel_param *kp)
{
	unsigned int bus;
	struct i2c_adapter *adap;
	struct pinctrl *p;
	struct pinctrl_state *st;
	int ret;

	if (kstrtouint(val, 0, &bus))
		return -EINVAL;
	adap = i2c_get_adapter(bus);
	if (!adap)
		return -ENODEV;
	p = pinctrl_get(adap->dev.parent);
	if (IS_ERR(p)) {
		i2c_put_adapter(adap);
		return PTR_ERR(p);
	}
	st = pinctrl_lookup_state(p, "on_i2c");
	ret = IS_ERR(st) ? PTR_ERR(st) : pinctrl_select_state(p, st);
	pr_info("t2s_csis_clr: i2c-%u on_i2c -> %d\n", bus, ret);
	pinctrl_put(p);
	i2c_put_adapter(adap);
	return ret;
}

static const struct kernel_param_ops i2con_ops = { .set = i2con_set };
module_param_cb(i2con, &i2con_ops, NULL, 0200);

static int __init clr_init(void)
{
	ctl = ioremap(WDMA0_CTL, 0x100);
	return ctl ? 0 : -ENOMEM;
}

static void __exit clr_exit(void)
{
	rails_off();
	iounmap(ctl);
}

module_init(clr_init);
module_exit(clr_exit);
MODULE_LICENSE("GPL");
