/* ftest - laptop-side test client that behaves like feedbackd's fbd-dev-vibra.c (probe caps, gain, rumble, periodic, stop, erase). */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BPL (sizeof(unsigned long) * 8)
#define HAS(bit, a) ((int)(((a)[(bit) / BPL] >> ((bit) % BPL)) & 1))

static int find_dev(const char *want)
{
	for (int i = 0; i < 64; i++) {
		char p[64], name[128] = "";
		snprintf(p, sizeof p, "/dev/input/event%d", i);
		int fd = open(p, O_RDWR | O_NONBLOCK);
		if (fd < 0)
			continue;
		ioctl(fd, EVIOCGNAME(sizeof name), name);
		if (!strcmp(name, want)) {
			printf("found %s at %s\n", want, p);
			return fd;
		}
		close(fd);
	}
	return -1;
}

static int play(int fd, int id, int val)
{
	struct input_event ev = { .type = EV_FF, .code = id, .value = val };
	return write(fd, &ev, sizeof ev) == sizeof ev ? 0 : -1;
}

int main(int argc, char **argv)
{
	int fd = find_dev(argc > 1 ? argv[1] : "t2s-vibrator");
	unsigned long feat[1 + FF_MAX / BPL] = { 0 };
	struct ff_effect e;
	struct input_event gain = { .type = EV_FF, .code = FF_GAIN, .value = 0xC000 };

	if (fd < 0) { puts("device not found"); return 1; }
	if (ioctl(fd, EVIOCGBIT(EV_FF, sizeof feat), feat) < 0) { perror("EVIOCGBIT"); return 1; }
	printf("RUMBLE=%d PERIODIC=%d GAIN=%d\n", HAS(FF_RUMBLE, feat), HAS(FF_PERIODIC, feat), HAS(FF_GAIN, feat));
	if (!HAS(FF_RUMBLE, feat) || !HAS(FF_PERIODIC, feat)) return 1;
	if (write(fd, &gain, sizeof gain) != sizeof gain) perror("gain");

	/* 1: rumble, 100 ms, 50 % */
	memset(&e, 0, sizeof e); e.type = FF_RUMBLE; e.id = -1;
	e.u.rumble.strong_magnitude = 0xFFFF / 2; e.replay.length = 100;
	if (ioctl(fd, EVIOCSFF, &e) < 0) { perror("EVIOCSFF rumble"); return 1; }
	int rid = e.id; printf("rumble id %d\n", rid);
	play(fd, rid, 1); usleep(300000);
	/* replay the same effect, count 3 (feedbackd re-plays without re-upload) */
	play(fd, rid, 3); usleep(700000);
	/* stop in the middle of a long effect */
	memset(&e, 0, sizeof e); e.type = FF_RUMBLE; e.id = -1; e.u.rumble.strong_magnitude = 0xFFFF; e.replay.length = 2000;
	ioctl(fd, EVIOCSFF, &e); int lid = e.id; play(fd, lid, 1); usleep(200000);
	play(fd, lid, 0); ioctl(fd, EVIOCRMFF, lid); usleep(100000);
	/* periodic like feedbackd (delay 200 ms, 1 s) */
	memset(&e, 0, sizeof e); e.type = FF_PERIODIC; e.id = -1;
	e.u.periodic.waveform = FF_SINE; e.u.periodic.period = 10; e.u.periodic.magnitude = 0x7FFF / 2;
	e.replay.length = 500; e.replay.delay = 200;
	if (ioctl(fd, EVIOCSFF, &e) < 0) { perror("EVIOCSFF periodic"); return 1; }
	play(fd, e.id, 1); usleep(1000000);
	ioctl(fd, EVIOCRMFF, rid);
	puts("done");
	return 0;
}
