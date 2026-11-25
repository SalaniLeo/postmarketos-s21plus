// SPDX-License-Identifier: GPL-2.0
#include <linux/cpu.h>
#include <linux/cpu_pm.h>
#include <linux/cpuhotplug.h>
#include <linux/module.h>
#include <linux/percpu.h>
#include <clocksource/arm_arch_timer.h>
#include <asm/arch_timer.h>

/* CNTFRQ is firmware-owned and is not writable here. The existing kernel
 * CNTFRQ trap handler returns its configured rate. Trapping CNTVCT as well
 * is necessary because either user counter-enable bit permits CNTFRQ reads.
 */
#define USER_COUNTERS (ARCH_TIMER_USR_PCT_ACCESS_EN | ARCH_TIMER_USR_VCT_ACCESS_EN)

static DEFINE_PER_CPU(u32, original_access);
static DEFINE_PER_CPU(bool, managed);
static int hotplug_state;
static int restore_access = -1;
module_param(restore_access, int, 0400);
MODULE_PARM_DESC(restore_access, "Explicit original access mask for recovery; default captures each CPU");

static void trap_user_counters(void)
{
	arch_timer_set_cntkctl(arch_timer_get_cntkctl() & ~USER_COUNTERS);
}

static int timer_online(unsigned int cpu)
{
	per_cpu(original_access, cpu) = restore_access < 0 ?
		arch_timer_get_cntkctl() & USER_COUNTERS : restore_access;
	per_cpu(managed, cpu) = true;
	trap_user_counters();
	return 0;
}

static int timer_offline(unsigned int cpu)
{
	u32 control = arch_timer_get_cntkctl();

	per_cpu(managed, cpu) = false;
	arch_timer_set_cntkctl((control & ~USER_COUNTERS) | per_cpu(original_access, cpu));
	return 0;
}

static int timer_pm(struct notifier_block *nb, unsigned long action, void *data)
{
	if (this_cpu_read(managed) &&
	    (action == CPU_PM_EXIT || action == CPU_PM_ENTER_FAILED))
		trap_user_counters();
	return NOTIFY_OK;
}

static struct notifier_block timer_notifier = {
	.notifier_call = timer_pm,
	.priority = -100,
};

static int __init timer_fallback_init(void)
{
	int ret;

	if (restore_access < -1 || restore_access > USER_COUNTERS)
		return -EINVAL;
	ret = cpu_pm_register_notifier(&timer_notifier);

	if (ret)
		return ret;
	hotplug_state = cpuhp_setup_state(CPUHP_AP_ONLINE_DYN, "t2s/timer-fallback:online",
					 timer_online, timer_offline);
	if (hotplug_state < 0) {
		cpu_pm_unregister_notifier(&timer_notifier);
		return hotplug_state;
	}
	pr_info("t2s_timer_fallback: EL0 timer reads use existing kernel emulation\n");
	return 0;
}

static void __exit timer_fallback_exit(void)
{
	cpu_pm_unregister_notifier(&timer_notifier);
	cpuhp_remove_state(hotplug_state);
	pr_info("t2s_timer_fallback: restored user counter access\n");
}

module_init(timer_fallback_init);
module_exit(timer_fallback_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Reversible kernel timer-read fallback for invalid firmware CNTFRQ");
