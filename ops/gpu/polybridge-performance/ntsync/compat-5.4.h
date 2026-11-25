/* SPDX-License-Identifier: GPL-2.0-only */
#include <linux/compat.h>

#ifdef CONFIG_LOCKDEP
#error "The 5.4 compatibility layer requires adapting lockdep assertions for debug kernels"
#else
/* Upstream also compiles these assertions away when lockdep is disabled. */
#define lockdep_assert(condition) do { } while (0)
#endif

/* Linux 5.4 has this timer implementation but does not export it to modules.
 * Keep its semantics using the exported hrtimer sleeper operations.
 */
static int t2s_schedule_hrtimeout_range_clock(ktime_t *expires, u64 delta,
					    enum hrtimer_mode mode, clockid_t clock_id)
{
	struct hrtimer_sleeper t;

	if (expires && *expires == 0) {
		__set_current_state(TASK_RUNNING);
		return 0;
	}
	if (!expires) {
		schedule();
		return -EINTR;
	}
	hrtimer_init_sleeper_on_stack(&t, clock_id, mode);
	hrtimer_set_expires_range_ns(&t.timer, *expires, delta);
	hrtimer_sleeper_start_expires(&t, mode);
	if (likely(t.task))
		schedule();
	hrtimer_cancel(&t.timer);
	destroy_hrtimer_on_stack(&t.timer);
	__set_current_state(TASK_RUNNING);
	return !t.task ? 0 : -EINTR;
}

static long t2s_compat_ptr_ioctl(struct file *file, unsigned int cmd,
			       unsigned long arg)
{
	return file->f_op->unlocked_ioctl(file, cmd, (unsigned long)compat_ptr(arg));
}

#define schedule_hrtimeout_range_clock t2s_schedule_hrtimeout_range_clock
#define compat_ptr_ioctl t2s_compat_ptr_ioctl
