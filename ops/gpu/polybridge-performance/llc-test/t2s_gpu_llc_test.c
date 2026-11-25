// SPDX-License-Identifier: GPL-2.0
/* Temporary Exynos2100 cache-allocation experiment. No GPU register writes. */
#include <linux/init.h>
#include <linux/module.h>
#include <soc/samsung/exynos-sci.h>

static unsigned int ways = 16;
module_param(ways, uint, 0400);
MODULE_PARM_DESC(ways, "GPU LLC ways (1..16); released on module removal");

static int __init t2s_gpu_llc_test_init(void)
{
	unsigned int actual;
	int ret;

	if (!ways || ways > 16)
		return -EINVAL;
	if (llc_get_region_info(LLC_REGION_GPU))
		return -EBUSY;
	ret = llc_region_alloc(LLC_REGION_GPU, true, ways);
	actual = llc_get_region_info(LLC_REGION_GPU);
	if (ret || actual != ways) {
		llc_region_alloc(LLC_REGION_GPU, false, 0);
		pr_err("t2s_gpu_llc_test: allocation failed ret=%d actual=%u\n",
		       ret, actual);
		return ret < 0 ? ret : -EIO;
	}
	pr_info("t2s_gpu_llc_test: allocated %u GPU LLC ways\n", actual);
	return 0;
}

static void __exit t2s_gpu_llc_test_exit(void)
{
	llc_region_alloc(LLC_REGION_GPU, false, 0);
	pr_info("t2s_gpu_llc_test: released GPU LLC allocation\n");
}

module_init(t2s_gpu_llc_test_init);
module_exit(t2s_gpu_llc_test_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Temporary Exynos2100 GPU LLC allocation benchmark");
