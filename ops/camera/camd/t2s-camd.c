// SPDX-License-Identifier: GPL-2.0
/*
 * t2s-camd: publish the HAL-free S21+ cameras as PipeWire Video/Source nodes (media.role Camera).
 * When an app starts a node, the matching sensor is started with `iscap -P 0 -O /dev/shm/t2s-cam-<name>.rgb ...`;
 * each finished frame (rename -> IN_MOVED_TO) is copied into a PipeWire buffer. One sensor at a time;
 * stopped when the app disconnects.
 * Two ways to run it:
 *  - as root (OpenRC service t2s-camd): connects to the logged-in user's PipeWire (PIPEWIRE_RUNTIME_DIR),
 *    waits for it to appear and reconnects after logout/login; runs iscap directly.
 *  - as the user (dev setup, ops/camera/camd/deploy.sh): runs iscap through `sudo -n`.
 * Env: T2S_ISCAP (iscap path), T2S_CAM_LOGDIR, T2S_CAMS (comma list of cameras to publish: front,tele).
 * Build: gcc -O2 -Wall -o t2s-camd t2s-camd.c $(pkg-config --cflags --libs libpipewire-0.3)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/inotify.h>
#include <sys/wait.h>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/buffers.h>
#include <spa/pod/builder.h>
#include <spa/buffer/meta.h>
#include <time.h>

static const char *iscap = "/tmp/cam/iscap", *logdir = "/tmp/cam/logs";
static int as_root;
static volatile sig_atomic_t quit_req;
#define RAILS "/sys/module/t2s_csis_clr/parameters/rails"

struct cam {
	const char *name, *desc;
	int w, h, rails;
	const char *args[32];
	char shm[64];
	struct pw_stream *stream;
	struct spa_hook listener;
	pid_t pid;
	int stride;
};

static struct cam cams[] = {
	{ "front", "Front camera", 684, 912, 0,
	  { "-a", "0,0", "-d", "1", "-p", "1", "-W", "3648", "-H", "2736", "-x", "7",
	    "-E", "auto", "-K", "5", "-R", "90", "-M", "1", NULL } },
	{ "tele", "Rear telephoto camera", 1080, 1920, 1,
	  { "-a", "1,1", "-d", "2", "-p", "2", "-W", "7680", "-H", "4320", "-F", "16",
	    "-E", "auto", "-B", "11", "-A", "0x2d", "-J", "5", "-R", "270", "-M", "1", NULL } },
};
#define NCAM (sizeof(cams) / sizeof(cams[0]))

static struct pw_main_loop *mloop;

static void sudo_sh(const char *cmd)
{
	char c[512];
	snprintf(c, sizeof(c), as_root ? "sh -c '%s'" : "sudo -n sh -c '%s'", cmd);
	if (system(c) != 0)
		fprintf(stderr, "t2s-camd: failed: %s\n", c);
}

static void cam_stop(struct cam *c)
{
	char cmd[256];

	if (c->pid <= 0)
		return;
	fprintf(stderr, "t2s-camd: stop %s (pid %d)\n", c->name, c->pid);
	/*
	 * iscap runs as root: signal it through sudo via its pid file (written once streaming); it stops
	 * the stream cleanly. Resend every second (start-up race), SIGHUP after 10 s, give up after 20 s.
	 */
	for (int i = 0; i < 400; i++) {
		if (waitpid(c->pid, NULL, WNOHANG) == c->pid)
			goto done;
		if (i % 20 == 0) {
			snprintf(cmd, sizeof(cmd), "[ -f %s.pid ] && kill -%s $(cat %s.pid); true",
				c->shm, i < 200 ? "TERM" : "HUP", c->shm);
			sudo_sh(cmd);
		}
		usleep(50000);
	}
	fprintf(stderr, "t2s-camd: %s (pid %d) did not stop\n", c->name, c->pid);
done:
	c->pid = 0;
	if (c->rails)
		sudo_sh("echo 0 > " RAILS);
}

static void cam_start(struct cam *c)
{
	const char *argv[48];
	int n = 0;
	char log[128];

	for (unsigned i = 0; i < NCAM; i++)
		if (&cams[i] != c)
			cam_stop(&cams[i]);
	if (c->pid > 0)
		return;
	if (c->rails)
		sudo_sh("echo 1 > " RAILS);
	if (!as_root) {
		argv[n++] = "sudo";
		argv[n++] = "-n";
	}
	argv[n++] = iscap;
	for (int i = 0; c->args[i]; i++)
		argv[n++] = c->args[i];
	argv[n++] = "-S";
	argv[n++] = "7";
	argv[n++] = "-P";
	argv[n++] = "0";
	argv[n++] = "-O";
	argv[n++] = c->shm;
	argv[n] = NULL;
	snprintf(log, sizeof(log), "%s/camd-%s.log", logdir, c->name);
	pid_t pid = fork();
	if (pid == 0) {
		sigset_t all;
		sigfillset(&all);
		sigprocmask(SIG_UNBLOCK, &all, NULL);	/* pw_loop_add_signal blocked INT/TERM */
		int fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd >= 0) {
			dup2(fd, 1);
			dup2(fd, 2);
		}
		setsid();
		execvp(argv[0], (char **)argv);
		_exit(127);
	}
	c->pid = pid;
	fprintf(stderr, "t2s-camd: start %s (pid %d, log %s)\n", c->name, pid, log);
}

static void on_state(void *data, enum pw_stream_state old, enum pw_stream_state state, const char *err)
{
	struct cam *c = data;

	fprintf(stderr, "t2s-camd: %s %s -> %s%s%s\n", c->name, pw_stream_state_as_string(old),
		pw_stream_state_as_string(state), err ? ": " : "", err ? err : "");
	if (state == PW_STREAM_STATE_STREAMING)
		cam_start(c);
	else if (old == PW_STREAM_STATE_STREAMING)
		cam_stop(c);
	if (state == PW_STREAM_STATE_ERROR || (state == PW_STREAM_STATE_UNCONNECTED && old != PW_STREAM_STATE_CONNECTING))
		pw_main_loop_quit(mloop);	/* PipeWire went away (logout): reconnect from main() */
}

static void on_param_changed(void *data, uint32_t id, const struct spa_pod *param)
{
	struct cam *c = data;
	uint8_t buf[512];
	struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
	const struct spa_pod *params[2];

	if (!param || id != SPA_PARAM_Format)
		return;
	c->stride = SPA_ROUND_UP_N(c->w * 3, 4);
	params[0] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
		SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(8, 2, 16),
		SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
		SPA_PARAM_BUFFERS_size, SPA_POD_Int(c->stride * c->h),
		SPA_PARAM_BUFFERS_stride, SPA_POD_Int(c->stride),
		SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd)));
	/* header meta: pts/seq, without it pipewiresrc (GStreamer apps) stalls after the first frame */
	params[1] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
		SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
		SPA_PARAM_META_size, SPA_POD_Int(sizeof(struct spa_meta_header)));
	pw_stream_update_params(c->stream, params, 2);
}

/* copy the newest frame file (u32 w, u32 h, RGB24) into a PipeWire buffer */
static void on_process(void *data)
{
	struct cam *c = data;
	struct pw_buffer *pb = pw_stream_dequeue_buffer(c->stream);
	struct spa_data *d;
	uint32_t hdr[2];
	static unsigned calls, nobuf, bad, ok;

	if (++calls % 60 == 0)
		fprintf(stderr, "t2s-camd: %s process %u nobuf %u bad %u ok %u\n", c->name, calls, nobuf, bad, ok);
	if (!pb) {
		nobuf++;
		return;
	}
	d = &pb->buffer->datas[0];
	d->chunk->size = 0;
	int fd = open(c->shm, O_RDONLY);
	if (fd >= 0 && d->data && read(fd, hdr, 8) == 8 && (int)hdr[0] == c->w && (int)hdr[1] == c->h) {
		uint8_t *dst = d->data;
		size_t row = (size_t)c->w * 3;
		int y;
		for (y = 0; y < c->h; y++)
			if (read(fd, dst + (size_t)y * c->stride, row) != (ssize_t)row)
				break;
		if (y == c->h) {
			struct spa_meta_header *mh = spa_buffer_find_meta_data(pb->buffer, SPA_META_Header, sizeof(*mh));
			struct timespec ts;
			static uint64_t seq;
			ok++;
			if (mh) {
				clock_gettime(CLOCK_MONOTONIC, &ts);
				mh->pts = SPA_TIMESPEC_TO_NSEC(&ts);
				mh->flags = 0;
				mh->seq = seq++;
				mh->dts_offset = 0;
			}
			d->chunk->offset = 0;
			d->chunk->stride = c->stride;
			d->chunk->size = c->stride * c->h;
		}
	}
	if (!d->chunk->size)
		bad++;
	if (fd >= 0)
		close(fd);
	pw_stream_queue_buffer(c->stream, pb);
}

static const struct pw_stream_events stream_events = {
	PW_VERSION_STREAM_EVENTS,
	.state_changed = on_state,
	.param_changed = on_param_changed,
	.process = on_process,
};

static void on_inotify(void *data, int fd, uint32_t mask)
{
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	ssize_t len;

	while ((len = read(fd, buf, sizeof(buf))) > 0)
		for (char *p = buf; p < buf + len;) {
			struct inotify_event *ev = (struct inotify_event *)p;
			for (unsigned i = 0; i < NCAM; i++)
				if (ev->len && cams[i].pid > 0 && !strcmp(ev->name, cams[i].shm + strlen("/dev/shm/")))
					pw_stream_trigger_process(cams[i].stream);
			p += sizeof(*ev) + ev->len;
		}
}

static void on_quit(void *data, int sig)
{
	quit_req = 1;
	pw_main_loop_quit(mloop);
}

static void on_sig(int sig) { quit_req = 1; }

static int enabled(const char *name)
{
	const char *l = getenv("T2S_CAMS");
	size_t n = strlen(name);
	if (!l || !*l)
		return 1;
	for (const char *p = l; (p = strstr(p, name)); p += n)
		if ((p == l || p[-1] == ',') && (p[n] == ',' || !p[n]))
			return 1;
	return 0;
}

/* wait until the PipeWire socket exists (user logged in); 0 = ready, -1 = quit requested */
static int wait_pipewire(void)
{
	const char *d = getenv("PIPEWIRE_RUNTIME_DIR");
	char sock[256];
	sigset_t all;
	struct sigaction sa = { .sa_handler = on_sig };

	if (!d) d = getenv("XDG_RUNTIME_DIR");
	if (!d) return 0;
	snprintf(sock, sizeof(sock), "%s/pipewire-0", d);
	sigfillset(&all);
	sigprocmask(SIG_UNBLOCK, &all, NULL);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	for (int i = 0; access(sock, F_OK) != 0; i++) {
		if (quit_req)
			return -1;
		if (i == 0)
			fprintf(stderr, "t2s-camd: waiting for %s\n", sock);
		sleep(2);
	}
	sleep(2);	/* let pipewire/wireplumber finish starting */
	return quit_req ? -1 : 0;
}

static int run_once(int ifd)
{
	uint8_t buf[1024];
	const struct spa_pod *params[1];
	int n = 0;

	mloop = pw_main_loop_new(NULL);
	struct pw_loop *loop = pw_main_loop_get_loop(mloop);
	pw_loop_add_signal(loop, SIGINT, on_quit, NULL);
	pw_loop_add_signal(loop, SIGTERM, on_quit, NULL);
	pw_loop_add_io(loop, ifd, SPA_IO_IN, false, on_inotify, NULL);

	for (unsigned i = 0; i < NCAM; i++) {
		struct cam *c = &cams[i];
		struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
		char nname[64];

		c->stream = NULL;
		if (!enabled(c->name))
			continue;
		snprintf(c->shm, sizeof(c->shm), "/dev/shm/t2s-cam-%s.rgb", c->name);
		snprintf(nname, sizeof(nname), "t2s-camera-%s", c->name);
		c->stream = pw_stream_new_simple(loop, nname,
			pw_properties_new(PW_KEY_MEDIA_TYPE, "Video",
				PW_KEY_MEDIA_CATEGORY, "Capture",
				PW_KEY_MEDIA_ROLE, "Camera",
				PW_KEY_MEDIA_CLASS, "Video/Source",
				PW_KEY_NODE_NAME, nname,
				PW_KEY_NODE_DESCRIPTION, c->desc,
				PW_KEY_NODE_NICK, c->desc,
				NULL),
			&stream_events, c);
		params[0] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
			SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
			SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
			SPA_FORMAT_VIDEO_format, SPA_POD_Id(SPA_VIDEO_FORMAT_RGB),
			SPA_FORMAT_VIDEO_size, SPA_POD_Rectangle(&SPA_RECTANGLE(c->w, c->h)),
			SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&SPA_FRACTION(30, 1)));
		if (!c->stream || pw_stream_connect(c->stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
				PW_STREAM_FLAG_DRIVER | PW_STREAM_FLAG_MAP_BUFFERS, params, 1) < 0) {
			fprintf(stderr, "t2s-camd: connect %s failed\n", c->name);
			if (c->stream) pw_stream_destroy(c->stream);
			c->stream = NULL;
			continue;
		}
		n++;
	}
	if (n) {
		fprintf(stderr, "t2s-camd: running (%d cameras)\n", n);
		pw_main_loop_run(mloop);
	}
	for (unsigned i = 0; i < NCAM; i++) {
		cam_stop(&cams[i]);
		if (cams[i].stream)
			pw_stream_destroy(cams[i].stream);
		cams[i].stream = NULL;
	}
	pw_main_loop_destroy(mloop);
	mloop = NULL;
	return n;
}

int main(int argc, char **argv)
{
	pw_init(&argc, &argv);
	as_root = geteuid() == 0;
	if (getenv("T2S_ISCAP")) iscap = getenv("T2S_ISCAP");
	if (getenv("T2S_CAM_LOGDIR")) logdir = getenv("T2S_CAM_LOGDIR");

	int ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (ifd < 0 || inotify_add_watch(ifd, "/dev/shm", IN_MOVED_TO) < 0) {
		perror("inotify");
		return 1;
	}
	/* as root (service): survive logout/login and a late PipeWire; as user: run once */
	do {
		if (wait_pipewire() < 0)
			break;
		run_once(ifd);
		if (!quit_req && as_root) {
			fprintf(stderr, "t2s-camd: PipeWire connection ended, reconnecting\n");
			sleep(3);
		}
	} while (!quit_req && as_root);
	close(ifd);
	pw_deinit();
	return 0;
}
