/*
 * t2s-vibrad - expose Samsung's sec_vibrator "timed_output" sysfs vibrator as a
 * force-feedback input device (via uinput) so that feedbackd (GNOME haptics,
 * notification / ringtone vibration) can use it.
 *
 * feedbackd only drives input devices that advertise FF_RUMBLE + FF_PERIODIC and
 * carry the udev property FEEDBACKD_TYPE=vibra (see 71-t2s-vibra.rules).
 * The Galaxy S21+ exposes its CS40L25A haptic driver as
 *   /sys/class/timed_output/vibrator/{enable,intensity}
 *     enable    = write N: vibrate for N ms (driver clamps to 10000), 0 = stop
 *     intensity = 0..10000
 *
 * Usage: t2s-vibrad [-s sysfs_dir] [-n name] [-m min_intensity] [-x max_ms] [-v]
 * Runs in the foreground (supervise-daemon / OpenRC "command_background").
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MAX_EFFECTS   16
#define DRV_MAX_MS    10000          /* MAX_TIMEOUT in sec_vibrator.h  */
#define DRV_MAX_INT   10000          /* MAX_INTENSITY in sec_vibrator.h */

struct effect {
	int used;
	struct ff_effect e;
};

static struct effect effects[MAX_EFFECTS];
static int gain = 0xFFFF;               /* FF_GAIN, 0..0xFFFF */
static int verbose;
static const char *sysfs_dir = "/sys/class/timed_output/vibrator";
static int min_intensity = 2000;        /* below this the CS40L25A is barely perceptible */
static int max_ms = 3000;               /* hard cap per pulse, protects against runaway effects */
static int min_len_ms = 1;              /* floor per pulse: very short pulses (12 ms key taps) are imperceptible */
static volatile sig_atomic_t quit;

/* playback state: one motor, one effect at a time */
static struct {
	int id;                 /* effect being played, -1 = none */
	int plays_left;         /* remaining repetitions (FF play count) */
	int64_t start_at;       /* monotonic ms when the next pulse starts, -1 = none */
	int64_t end_at;         /* monotonic ms when the current pulse ends, -1 = none */
} play = { .id = -1, .start_at = -1, .end_at = -1 };

static int64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int sysfs_write(const char *file, const char *val)
{
	char path[PATH_MAX];
	static int warned;
	int fd;
	ssize_t ret;

	snprintf(path, sizeof(path), "%s/%s", sysfs_dir, file);
	fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	if (fd < 0) {
		if (!warned++)
			fprintf(stderr, "t2s-vibrad: open %s: %s\n", path, strerror(errno));
		return -1;
	}
	ret = write(fd, val, strlen(val));
	if (ret < 0 && !warned++)
		fprintf(stderr, "t2s-vibrad: write %s: %s\n", path, strerror(errno));
	close(fd);
	return ret < 0 ? -1 : 0;
}

static void motor_stop(void)
{
	sysfs_write("enable", "0");
	play.end_at = -1;
}

static int clampi(int v, int lo, int hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

/* magnitude of an effect as a fraction 0..65535 */
static int effect_strength(const struct ff_effect *e)
{
	int m = 0;

	switch (e->type) {
	case FF_RUMBLE:
		m = e->u.rumble.strong_magnitude;
		if (e->u.rumble.weak_magnitude > m)
			m = e->u.rumble.weak_magnitude;
		break;
	case FF_PERIODIC:
		m = abs(e->u.periodic.magnitude) * 2;   /* s16 range -> u16 */
		break;
	case FF_CONSTANT:
		m = abs(e->u.constant.level) * 2;
		break;
	default:
		m = 0xFFFF;
	}
	return clampi(m, 0, 0xFFFF);
}

static void start_pulse(const struct ff_effect *e)
{
	static int last_intensity = -1;
	char buf[16];
	int strength = (int)(((int64_t)effect_strength(e) * gain) / 0xFFFF);
	int intensity, len = e->replay.length;

	if (strength <= 0)
		return;
	intensity = min_intensity + (int)(((int64_t)(DRV_MAX_INT - min_intensity) * strength) / 0xFFFF);
	intensity = clampi(intensity, 0, DRV_MAX_INT);
	if (len <= 0)
		len = 50;
	len = clampi(len, min_len_ms, max_ms < DRV_MAX_MS ? max_ms : DRV_MAX_MS);

	if (intensity != last_intensity) {
		snprintf(buf, sizeof(buf), "%d", intensity);
		if (sysfs_write("intensity", buf) == 0)
			last_intensity = intensity;
	}
	snprintf(buf, sizeof(buf), "%d", len);
	sysfs_write("enable", buf);
	play.end_at = now_ms() + len;
	if (verbose)
		fprintf(stderr, "pulse id=%d %d ms intensity %d\n", e->id, len, intensity);
}

static void play_stop(void)
{
	if (play.id >= 0 || play.end_at >= 0)
		motor_stop();
	play.id = -1;
	play.plays_left = 0;
	play.start_at = -1;
}

static void play_start(int id, int count)
{
	if (id < 0 || id >= MAX_EFFECTS || !effects[id].used) {
		if (verbose)
			fprintf(stderr, "play of unknown effect %d\n", id);
		return;
	}
	if (count <= 0) {            /* value 0 = stop */
		if (id == play.id)
			play_stop();
		return;
	}
	play_stop();                 /* a new effect pre-empts the old one */
	play.id = id;
	play.plays_left = count;
	play.start_at = now_ms() + clampi(effects[id].e.replay.delay, 0, 60000);
}

/* called when the poll timeout expires */
static void play_tick(void)
{
	int64_t t = now_ms();

	if (play.id < 0)
		return;
	if (play.end_at >= 0 && t >= play.end_at) {
		play.end_at = -1;
		if (play.plays_left <= 0) {
			play.id = -1;
			play.start_at = -1;
		}
	}
	if (play.start_at >= 0 && t >= play.start_at && play.plays_left > 0) {
		const struct ff_effect *e = &effects[play.id].e;

		start_pulse(e);
		play.plays_left--;
		/* next repetition: after this pulse + its delay */
		play.start_at = play.plays_left > 0
			? now_ms() + (e->replay.length > 0 ? e->replay.length : 50) + e->replay.delay
			: -1;
		if (play.plays_left <= 0 && play.end_at < 0)
			play.id = -1;
	}
}

static int next_timeout_ms(void)
{
	int64_t t = now_ms(), next = -1;

	if (play.start_at >= 0)
		next = play.start_at;
	if (play.end_at >= 0 && (next < 0 || play.end_at < next))
		next = play.end_at;
	if (next < 0)
		return -1;
	return next <= t ? 0 : (int)(next - t);
}

static int uinput_open(const char *name)
{
	struct uinput_user_dev uidev;
	int fd = open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0) {
		perror("t2s-vibrad: /dev/uinput");
		return -1;
	}
	memset(&uidev, 0, sizeof(uidev));
	snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "%s", name);
	uidev.id.bustype = BUS_VIRTUAL;
	uidev.id.vendor = 0x144d;     /* Samsung */
	uidev.id.product = 0x0001;
	uidev.id.version = 1;
	uidev.ff_effects_max = MAX_EFFECTS;

	if (ioctl(fd, UI_SET_EVBIT, EV_FF) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_RUMBLE) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_PERIODIC) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_SINE) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_SQUARE) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_CONSTANT) < 0 ||
	    ioctl(fd, UI_SET_FFBIT, FF_GAIN) < 0) {
		perror("t2s-vibrad: UI_SET_*BIT");
		close(fd);
		return -1;
	}
	if (write(fd, &uidev, sizeof(uidev)) != sizeof(uidev) || ioctl(fd, UI_DEV_CREATE) < 0) {
		perror("t2s-vibrad: create uinput device");
		close(fd);
		return -1;
	}
	return fd;
}

static void handle_event(int fd, const struct input_event *ev)
{
	if (ev->type == EV_UINPUT && ev->code == UI_FF_UPLOAD) {
		struct uinput_ff_upload up;

		memset(&up, 0, sizeof(up));
		up.request_id = (__u32)ev->value;
		if (ioctl(fd, UI_BEGIN_FF_UPLOAD, &up) < 0)
			return;
		if (up.effect.id >= 0 && up.effect.id < MAX_EFFECTS) {
			effects[up.effect.id].used = 1;
			effects[up.effect.id].e = up.effect;
			up.retval = 0;
			if (verbose)
				fprintf(stderr, "upload id=%d type=0x%x len=%d delay=%d interval=%d\n", up.effect.id, up.effect.type,
					up.effect.replay.length, up.effect.replay.delay, up.effect.trigger.interval);
		} else {
			up.retval = -EINVAL;
		}
		ioctl(fd, UI_END_FF_UPLOAD, &up);
	} else if (ev->type == EV_UINPUT && ev->code == UI_FF_ERASE) {
		struct uinput_ff_erase er;

		memset(&er, 0, sizeof(er));
		er.request_id = (__u32)ev->value;
		if (ioctl(fd, UI_BEGIN_FF_ERASE, &er) < 0)
			return;
		if (er.effect_id < MAX_EFFECTS) {
			if ((int)er.effect_id == play.id)
				play_stop();
			effects[er.effect_id].used = 0;
			er.retval = 0;
		} else {
			er.retval = -EINVAL;
		}
		ioctl(fd, UI_END_FF_ERASE, &er);
	} else if (ev->type == EV_FF) {
		if (ev->code == FF_GAIN)
			gain = clampi(ev->value, 0, 0xFFFF);
		else {
			if (verbose)
				fprintf(stderr, "play id=%d value=%d\n", ev->code, ev->value);
			play_start(ev->code, ev->value);
		}
	}
}

static void on_signal(int sig)
{
	(void)sig;
	quit = 1;
}

int main(int argc, char **argv)
{
	const char *name = "t2s-vibrator";
	struct sigaction sa;
	struct pollfd pfd;
	int fd, opt;

	while ((opt = getopt(argc, argv, "s:n:m:x:l:vh")) != -1) {
		switch (opt) {
		case 's': sysfs_dir = optarg; break;
		case 'n': name = optarg; break;
		case 'm': min_intensity = clampi(atoi(optarg), 0, DRV_MAX_INT); break;
		case 'x': max_ms = clampi(atoi(optarg), 1, DRV_MAX_MS); break;
		case 'l': min_len_ms = clampi(atoi(optarg), 1, DRV_MAX_MS); break;
		case 'v': verbose = 1; break;
		default:
			fprintf(stderr, "usage: %s [-s sysfs_dir] [-n name] [-m min_intensity 0-10000] [-x max_ms] [-v]\n", argv[0]);
			return opt == 'h' ? 0 : 2;
		}
	}

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	fd = uinput_open(name);
	if (fd < 0)
		return 1;
	pfd.fd = fd;
	pfd.events = POLLIN;

	while (!quit) {
		int r = poll(&pfd, 1, next_timeout_ms());

		if (r < 0 && errno != EINTR)
			break;
		if (r > 0 && (pfd.revents & POLLIN)) {
			struct input_event ev;

			while (read(fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev))
				handle_event(fd, &ev);
		}
		play_tick();
	}

	motor_stop();
	ioctl(fd, UI_DEV_DESTROY);
	close(fd);
	return 0;
}
