// SPDX-License-Identifier: GPL-2.0
/* Read-only snapshot. No GPU, coherency, cache-hint or clock register writes.
 * Hold the existing driver's runtime-PM reference while reading powered MMIO.
 * The Samsung sysreg offsets come from gpexbe_llc_coherency.c in the r23 tree.
 */
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#define MALI_SHADER_PRESENT 0x0100
#define MALI_SHADER_READY 0x0140
#define MALI_L2_MMU_CONFIG 0x0f0c
#define SYSREG_G3D_BASE 0x18420000

static unsigned int shader_present, shader_ready, l2_mmu_config;
static unsigned int coherency, aruser, awuser, user_reg4;
module_param(shader_present, uint, 0444);
module_param(shader_ready, uint, 0444);
module_param(l2_mmu_config, uint, 0444);
module_param(coherency, uint, 0444);
module_param(aruser, uint, 0444);
module_param(awuser, uint, 0444);
module_param(user_reg4, uint, 0444);

static int __init t2s_gpu_readout_init(void)
{
	struct device *dev;
	struct resource *res;
	void __iomem *gpu = NULL, *sysreg = NULL;
	int ret;

	dev = bus_find_device_by_name(&platform_bus_type, NULL, "18500000.mali");
	if (!dev)
		return -ENODEV;
	if (!dev->driver || strcmp(dev->driver->name, "panfrost")) {
		ret = -ENODEV;
		goto put_dev;
	}
	ret = pm_runtime_get_sync(dev);
	if (ret < 0) {
		pm_runtime_put_noidle(dev);
		goto put_dev;
	}
	res = platform_get_resource(to_platform_device(dev), IORESOURCE_MEM, 0);
	if (!res || res->start != 0x18500000 || resource_size(res) < 0x1000) {
		ret = -ENODEV;
		goto put_pm;
	}
	gpu = ioremap(res->start, 0x1000);
	sysreg = ioremap(SYSREG_G3D_BASE, 0x1000);
	if (!gpu || !sysreg) {
		ret = -ENOMEM;
		goto put_maps;
	}
	shader_present = readl(gpu + MALI_SHADER_PRESENT);
	shader_ready = readl(gpu + MALI_SHADER_READY);
	l2_mmu_config = readl(gpu + MALI_L2_MMU_CONFIG);
	coherency = readl(sysreg + 0x400);
	aruser = readl(sysreg + 0x420);
	awuser = readl(sysreg + 0x440);
	user_reg4 = readl(sysreg + 0x010);
	pr_info("t2s_gpu_readout: present=%#x ready=%#x l2=%#x coh=%#x ar=%#x aw=%#x user4=%#x\n",
		shader_present, shader_ready, l2_mmu_config, coherency, aruser, awuser, user_reg4);
	ret = 0;
put_maps:
	if (sysreg)
		iounmap(sysreg);
	if (gpu)
		iounmap(gpu);
put_pm:
	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);
put_dev:
	put_device(dev);
	return ret;
}

static void __exit t2s_gpu_readout_exit(void) { }
module_init(t2s_gpu_readout_init);
module_exit(t2s_gpu_readout_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Temporary read-only Exynos2100 Panfrost core/cache-hint snapshot");
