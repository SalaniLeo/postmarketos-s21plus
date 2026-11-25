// SPDX-License-Identifier: GPL-2.0
/*
 * t2s-accel-bridge: Samsung SSP (BCM477x sensor hub) accelerometer -> uinput
 * accelerometer, so iio-sensor-proxy's "input-accel" driver picks it up
 * (udev sets ID_INPUT_ACCELEROMETER=1 for INPUT_PROP_ACCELEROMETER devices).
 *
 * iio-sensor-proxy input-accel reads ABS_X/Y/Z with EVIOCGABS and uses a fixed
 * scale of 256 counts = 1 g. The SSP accel reports s16 with 4096 LSB/g.
 *
 * Modes:
 *   --fake [period_s]   cycle normal/left/bottom-up/right every period_s (default 5)
 *   --fixed X Y Z       hold one vector (units: 256 = 1 g)
 *   --iio               read /dev/iio:deviceN named "accelerometer_sensor"
 *                       (14-byte records: 3 x s16 + u64 timestamp; Android axis
 *                       convention, negated here to the IIO convention)
 * Options: --no-enable  do not write the SSP enable bitmask / poll_delay
 *          --delay-ms N poll delay requested from the hub (default 100)
 *          -v           print every sample
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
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

#define G_UINPUT 256        /* iio-sensor-proxy input-accel: 1 g */
#define G_SSP 4096          /* SSP accel (icm42632m / lsm6dso): 1 g */
#define REC_SIZE 14
#define SSP_ENABLE "/sys/class/sensors/ssp_sensor/enable"

static volatile sig_atomic_t stop;
static int verbose;
static void on_sig(int s) { (void)s; stop = 1; }

static int ui_fd = -1;

static int ui_create(void)
{
	struct uinput_setup us;
	struct uinput_abs_setup a;
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) { perror("open /dev/uinput"); return -1; }
	if (ioctl(fd, UI_SET_EVBIT, EV_ABS) < 0 || ioctl(fd, UI_SET_PROPBIT, INPUT_PROP_ACCELEROMETER) < 0) {
		perror("uinput setbit"); close(fd); return -1;
	}
	for (int ax = ABS_X; ax <= ABS_Z; ax++) {
		ioctl(fd, UI_SET_ABSBIT, ax);
		memset(&a, 0, sizeof(a));
		a.code = ax;
		a.absinfo.minimum = -8 * G_UINPUT;
		a.absinfo.maximum = 8 * G_UINPUT;
		a.absinfo.fuzz = 0;
		a.absinfo.resolution = G_UINPUT;
		if (ioctl(fd, UI_ABS_SETUP, &a) < 0) { perror("UI_ABS_SETUP"); close(fd); return -1; }
	}
	memset(&us, 0, sizeof(us));
	us.id.bustype = BUS_VIRTUAL;
	us.id.vendor = 0x5354;  /* "ST" */
	us.id.product = 0x0001;
	snprintf(us.name, sizeof(us.name), "t2s-accel");
	if (ioctl(fd, UI_DEV_SETUP, &us) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
		perror("uinput create"); close(fd); return -1;
	}
	return fd;
}

static void ui_emit(int x, int y, int z)
{
	struct input_event ev[4];
	memset(ev, 0, sizeof(ev));
	ev[0].type = EV_ABS; ev[0].code = ABS_X; ev[0].value = x;
	ev[1].type = EV_ABS; ev[1].code = ABS_Y; ev[1].value = y;
	ev[2].type = EV_ABS; ev[2].code = ABS_Z; ev[2].value = z;
	ev[3].type = EV_SYN; ev[3].code = SYN_REPORT;
	if (write(ui_fd, ev, sizeof(ev)) < 0 && errno != EAGAIN)
		perror("uinput write");
	if (verbose)
		printf("accel %d %d %d\n", x, y, z), fflush(stdout);
}

static int write_str(const char *path, const char *val)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC), r;
	if (fd < 0) return -errno;
	r = write(fd, val, strlen(val)) < 0 ? -errno : 0;
	close(fd);
	return r;
}

static int read_str(const char *path, char *buf, size_t n)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t r;
	if (fd < 0) return -errno;
	r = read(fd, buf, n - 1);
	close(fd);
	if (r < 0) return -errno;
	buf[r] = 0;
	while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == ' ')) buf[--r] = 0;
	return 0;
}

static int find_iio(char *sysdir, size_t n, int *idx)
{
	DIR *d = opendir("/sys/bus/iio/devices");
	struct dirent *e;
	char p[512], name[64];
	if (!d) return -1;
	while ((e = readdir(d))) {
		if (strncmp(e->d_name, "iio:device", 10)) continue;
		snprintf(p, sizeof(p), "/sys/bus/iio/devices/%s/name", e->d_name);
		if (read_str(p, name, sizeof(name)) == 0 && !strcmp(name, "accelerometer_sensor")) {
			snprintf(sysdir, n, "/sys/bus/iio/devices/%s", e->d_name);
			*idx = atoi(e->d_name + 10);
			closedir(d);
			return 0;
		}
	}
	closedir(d);
	return -1;
}

static void ssp_accel_enable(int on, int delay_ms, const char *sysdir)
{
	char buf[64], p[512];
	unsigned long long mask = 0;
	if (on) {
		snprintf(p, sizeof(p), "%s/poll_delay", sysdir);
		snprintf(buf, sizeof(buf), "%lld", (long long)delay_ms * 1000000LL);
		if (write_str(p, buf)) fprintf(stderr, "warn: %s not written\n", p);
	}
	if (read_str(SSP_ENABLE, buf, sizeof(buf)) == 0)
		mask = strtoull(buf, NULL, 10);
	mask = on ? (mask | 1ULL) : (mask & ~1ULL);  /* bit 0 = ACCELEROMETER_SENSOR */
	snprintf(buf, sizeof(buf), "%llu", mask);
	if (write_str(SSP_ENABLE, buf)) fprintf(stderr, "warn: %s not written\n", SSP_ENABLE);
}

static int run_iio(int enable, int delay_ms)
{
	char sysdir[256], dev[64], p[512];
	unsigned char rec[REC_SIZE * 32];
	int idx, fd;
	if (find_iio(sysdir, sizeof(sysdir), &idx)) {
		fprintf(stderr, "no IIO device named accelerometer_sensor\n");
		return 1;
	}
	/* best effort: generic IIO buffer switches, if this driver has them */
	snprintf(p, sizeof(p), "%s/buffer/enable", sysdir);
	write_str(p, "1");
	snprintf(dev, sizeof(dev), "/dev/iio:device%d", idx);
	fd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) { perror(dev); return 1; }
	if (enable) ssp_accel_enable(1, delay_ms, sysdir);
	fprintf(stderr, "reading %s (%s)\n", dev, sysdir);
	while (!stop) {
		struct pollfd pf = { .fd = fd, .events = POLLIN };
		int r = poll(&pf, 1, 1000);
		if (r <= 0) continue;
		ssize_t n = read(fd, rec, sizeof(rec));
		if (n < REC_SIZE) continue;
		/* only the newest complete record matters for orientation */
		unsigned char *last = rec + ((n / REC_SIZE) - 1) * REC_SIZE;
		int16_t v[3];
		memcpy(v, last, sizeof(v));
		/* SSP reports the Android convention (upright portrait: y = +1 g);
		 * iio-sensor-proxy expects the IIO one (upright: y = -1 g), so negate. */
		ui_emit(-v[0] * G_UINPUT / G_SSP, -v[1] * G_UINPUT / G_SSP, -v[2] * G_UINPUT / G_SSP);
	}
	if (enable) ssp_accel_enable(0, delay_ms, sysdir);
	close(fd);
	return 0;
}

int main(int argc, char **argv)
{
	int mode = 0, period = 5, enable = 1, delay_ms = 100, fx = 0, fy = 0, fz = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--fake")) { mode = 1; if (i + 1 < argc && argv[i + 1][0] != '-') period = atoi(argv[++i]); }
		else if (!strcmp(argv[i], "--fixed") && i + 3 < argc) { mode = 2; fx = atoi(argv[++i]); fy = atoi(argv[++i]); fz = atoi(argv[++i]); }
		else if (!strcmp(argv[i], "--iio")) mode = 3;
		else if (!strcmp(argv[i], "--no-enable")) enable = 0;
		else if (!strcmp(argv[i], "--delay-ms") && i + 1 < argc) delay_ms = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-v")) verbose = 1;
		else { fprintf(stderr, "usage: %s --fake [s] | --fixed X Y Z | --iio [--no-enable] [--delay-ms N] [-v]\n", argv[0]); return 2; }
	}
	if (!mode) { fprintf(stderr, "need a mode\n"); return 2; }
	signal(SIGINT, on_sig);
	signal(SIGTERM, on_sig);
	signal(SIGPIPE, SIG_IGN);
	ui_fd = ui_create();
	if (ui_fd < 0) return 1;
	int rc = 0;
	if (mode == 1) {
		/* device frame as iio-sensor-proxy expects (Android convention): y up = normal */
		static const int vec[4][3] = {
			{ 0, -G_UINPUT, 0 },   /* normal (portrait) */
			{ -G_UINPUT, 0, 0 },   /* left-up */
			{ 0, G_UINPUT, 0 },    /* bottom-up */
			{ G_UINPUT, 0, 0 },    /* right-up */
		};
		for (int k = 0; !stop; k = (k + 1) % 4) {
			for (int t = 0; t < period * 10 && !stop; t++) {
				ui_emit(vec[k][0], vec[k][1], vec[k][2]);
				usleep(100000);
			}
		}
	} else if (mode == 2) {
		while (!stop) { ui_emit(fx, fy, fz); usleep(200000); }
	} else {
		rc = run_iio(enable, delay_ms);
	}
	ioctl(ui_fd, UI_DEV_DESTROY);
	close(ui_fd);
	return rc;
}
