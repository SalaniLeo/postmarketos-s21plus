/*
 * iscap: HAL-free raw capture from the Samsung FIMC-IS (Pablo v9_1_0) sensor group.
 * Sensor leader node /dev/video(101+dev) + VC0 capture node /dev/video(210+4*dev).
 * Sensor runs "stand-alone" (scenario != NORMAL), so no ischain / DDK is involved.
 */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <linux/dma-buf.h>
#include <sys/stat.h>
#include <signal.h>
#include <math.h>
#include <linux/videodev2.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include "ion_uapi.h"
#include "is-metadata-vendor.h"

#define CID_FIMC_IS_BASE	(V4L2_CTRL_CLASS_CAMERA | 0x1000)
#define CID_SENSOR_BASE		(V4L2_CTRL_CLASS_CAMERA | 0x3000)
#define CID_IS_S_STREAM		(CID_FIMC_IS_BASE + 14)
#define CID_IS_G_STREAM		(CID_FIMC_IS_BASE + 15)
#define CID_IS_G_DTPSTATUS	(CID_FIMC_IS_BASE + 57)
#define CID_IS_G_MIPI_ERR	(CID_FIMC_IS_BASE + 62)
#define CID_IS_S_SENSOR_SIZE	(CID_FIMC_IS_BASE + 69)
#define CID_SENSOR_SET_EXTENDEDMODE (CID_SENSOR_BASE + 21)
/* +18/+19 reach sensor_module_s_ctrl; NEVER +1 (AE_TARGET), +12, +13: CALL_MOPS on NULL module->ops */
#define CID_SENSOR_SET_ANALOG_GAIN	(CID_SENSOR_BASE + 18)
#define CID_SENSOR_SET_DIGITAL_GAIN	(CID_SENSOR_BASE + 19)
#define CID_ACTUATOR_SET_POSITION	(CID_SENSOR_BASE + 201)	/* needs is-actuator-ak737x.ko */

#define META_SIZE		(32768 + 16384 + 8192)	/* SIZE_OF_META_PLANE (56 KB) */
#define VID_SS0			1	/* IS_VIDEO_SS0_NUM */
#define VID_SS0VC0		110	/* IS_VIDEO_SS0VC0_NUM */
#define MAXBUF			8

struct ionbuf { int fd; size_t len; void *va; };

static int ion_fd = -1;
static int verbose = 1;

static void logm(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logm(const char *fmt, ...)
{
	struct timespec ts;
	va_list ap;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	printf("[%5ld.%03ld] ", (long)ts.tv_sec, ts.tv_nsec / 1000000);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	fflush(stdout);
}

static int xioctl(int fd, unsigned long req, void *arg, const char *name)
{
	int r = ioctl(fd, req, arg);
	if (verbose || r < 0)
		logm("%-28s fd=%d -> %d%s%s\n", name, fd, r, r < 0 ? " errno=" : "",
			r < 0 ? strerror(errno) : "");
	return r;
}

static int ion_alloc(struct ionbuf *b, size_t len, int cached)
{
	struct ion_allocation_data a;
	memset(&a, 0, sizeof(a));
	a.len = (len + 4095) & ~(size_t)4095;
	a.heap_id_mask = 1u << 0;	/* ion_system_heap */
	a.flags = cached ? ION_FLAG_CACHED : 0;	/* cached: CPU access via DMA_BUF_IOCTL_SYNC */
	if (ioctl(ion_fd, ION_IOC_ALLOC, &a) < 0) {
		logm("ION_IOC_ALLOC %zu failed: %s\n", len, strerror(errno));
		return -1;
	}
	b->fd = a.fd;
	b->len = a.len;
	b->va = mmap(NULL, b->len, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
	if (b->va == MAP_FAILED) {
		logm("mmap dmabuf failed: %s\n", strerror(errno));
		return -1;
	}
	return 0;
}

static void dmabuf_sync(int fd, uint64_t flags)
{
	struct dma_buf_sync sy = { .flags = flags };
	if (ioctl(fd, DMA_BUF_IOCTL_SYNC, &sy) < 0)
		logm("DMA_BUF_IOCTL_SYNC 0x%llx: %s\n", (unsigned long long)flags, strerror(errno));
}

static int s_ctrl(int fd, uint32_t id, int32_t val, const char *name)
{
	struct v4l2_control c = { .id = id, .value = val };
	char n[64];
	snprintf(n, sizeof(n), "S_CTRL %s=0x%x", name, (unsigned)val);
	return xioctl(fd, VIDIOC_S_CTRL, &c, n);
}

static int g_ctrl(int fd, uint32_t id, const char *name)
{
	struct v4l2_control c = { .id = id };
	int r = ioctl(fd, VIDIOC_G_CTRL, &c);
	logm("G_CTRL %s -> %d value=%d\n", name, r, c.value);
	return r < 0 ? r : c.value;
}

static int s_fmt(int fd, uint32_t type, uint32_t fourcc, uint32_t w, uint32_t h, const char *name)
{
	struct v4l2_format f;
	memset(&f, 0, sizeof(f));
	f.type = type;
	f.fmt.pix_mp.width = w;
	f.fmt.pix_mp.height = h;
	f.fmt.pix_mp.pixelformat = fourcc;
	f.fmt.pix_mp.field = V4L2_FIELD_NONE;
	f.fmt.pix_mp.num_planes = 2;
	return xioctl(fd, VIDIOC_S_FMT, &f, name);
}

static int reqbufs(int fd, uint32_t type, uint32_t n, const char *name)
{
	struct v4l2_requestbuffers r;
	memset(&r, 0, sizeof(r));
	r.count = n;
	r.type = type;
	r.memory = V4L2_MEMORY_DMABUF;
	if (xioctl(fd, VIDIOC_REQBUFS, &r, name) < 0)
		return -1;
	return r.count;
}

static int qbuf(int fd, uint32_t type, int idx, struct ionbuf *img, struct ionbuf *meta,
	size_t img_len, const char *name)
{
	struct v4l2_buffer b;
	struct v4l2_plane p[2];
	memset(&b, 0, sizeof(b));
	memset(p, 0, sizeof(p));
	b.index = idx;
	b.type = type;
	b.memory = V4L2_MEMORY_DMABUF;
	b.m.planes = p;
	b.length = 2;
	p[0].m.fd = img->fd;
	p[0].length = img_len;
	p[1].m.fd = meta->fd;
	p[1].length = META_SIZE;
	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		p[0].bytesused = p[0].length;
		p[1].bytesused = p[1].length;
	}
	return xioctl(fd, VIDIOC_QBUF, &b, name);
}

static int dqbuf(int fd, uint32_t type, struct v4l2_buffer *b, struct v4l2_plane *p, const char *name)
{
	memset(b, 0, sizeof(*b));
	memset(p, 0, 2 * sizeof(*p));
	b->type = type;
	b->memory = V4L2_MEMORY_DMABUF;
	b->m.planes = p;
	b->length = 2;
	return xioctl(fd, VIDIOC_DQBUF, b, name);
}

static void stats(const uint8_t *d, size_t n, const char *tag)
{
	size_t i, same = 0, z = 0;
	uint64_t sum = 0;
	uint8_t mn = 255, mx = 0;
	for (i = 0; i < n; i++) {
		uint8_t v = d[i];
		sum += v;
		if (v < mn) mn = v;
		if (v > mx) mx = v;
		if (v == 0xA5) same++;
		if (v == 0) z++;
	}
	logm("%s: %zu bytes min=%u max=%u mean=%.2f fill(0xA5)=%zu zero=%zu\n", tag, n, mn, mx,
		n ? (double)sum / n : 0.0, same, z);
	printf("  head:");
	for (i = 0; i < 32 && i < n; i++)
		printf(" %02x", d[i]);
	printf("\n");
}

static void poke(const char *v)
{
	int fd = open("/sys/module/t2s_csis_clr/parameters/poke", O_WRONLY);
	if (fd < 0 || write(fd, v, strlen(v)) < 0)
		logm("poke %s: %s\n", v, strerror(errno));
	if (fd >= 0)
		close(fd);
}

/* CIS registers over the kernel I2C bus (16-bit address, big-endian 16-bit data) */
static int cis_rw(int fd, unsigned addr, uint16_t reg, int wr, uint16_t *val)
{
	uint8_t a[4] = { reg >> 8, reg & 0xff, wr ? *val >> 8 : 0, wr ? *val & 0xff : 0 }, d[2];
	struct i2c_msg m[2] = {
		{ .addr = addr, .flags = 0, .len = wr ? 4 : 2, .buf = a },
		{ .addr = addr, .flags = I2C_M_RD, .len = 2, .buf = d },
	};
	struct i2c_rdwr_ioctl_data x = { m, wr ? 1 : 2 };
	if (ioctl(fd, I2C_RDWR, &x) < 0)
		return -1;
	if (!wr)
		*val = (d[0] << 8) | d[1];
	return 0;
}

static unsigned cis_addr = 0x10;
static int cis_ow, cis_oh;
static void cis_expo(int bus, int lines)
{
	char n[32];
	uint16_t fll = 0, cit = 0, ag = 0, v, ow = 0, oh = 0;
	snprintf(n, sizeof(n), "/dev/i2c-%d", bus);
	int fd = open(n, O_RDWR);
	if (fd < 0) { logm("%s: %s\n", n, strerror(errno)); return; }
	cis_rw(fd, cis_addr, 0x0340, 0, &fll);
	cis_rw(fd, cis_addr, 0x0202, 0, &cit);
	cis_rw(fd, cis_addr, 0x0204, 0, &ag);
	cis_rw(fd, cis_addr, 0x034C, 0, &ow);
	cis_rw(fd, cis_addr, 0x034E, 0, &oh);
	cis_ow = ow; cis_oh = oh;
	logm("CIS fll %u coarse %u again 0x%04x out %ux%u\n", fll, cit, ag, ow, oh);
	if (lines) {
		v = lines < 0 ? fll - 4 : lines;
		if (cis_rw(fd, cis_addr, 0x0202, 1, &v) < 0) logm("CIS write 0x0202: %s\n", strerror(errno));
		cis_rw(fd, cis_addr, 0x0202, 0, &cit);
		logm("CIS coarse -> %u\n", cit);
	}
	close(fd);
}

/*
 * Auto exposure over CIS I2C (SMIA: 0x0340 frame length lines, 0x0202 coarse integration lines,
 * 0x0204 analog gain, 32 = 1x). Order like a phone AE: exposure up to the 30 fps frame time, analog
 * gain to 4x, then longer frames (down to 10 fps), then gain to 16x. The sensor applies values ~2 frames
 * late: step every 3rd frame, deadband 15 %, at most 4x per step.
 */
struct ae { int fd, base, fll, lines, n; float gain; };
#define AE_TARGET 110.0f	/* green mean above black (10-bit), ~11 % linear: keeps highlights */
#define AE_FLL_MAX 3		/* longest frame = 3x the mode's frame length (30 -> 10 fps) */
static void ae_write(struct ae *a, int fll)
{
	uint16_t f = fll, l = a->lines, g = (uint16_t)(a->gain * 32 + 0.5f);
	if (fll > a->fll)	/* coarse must stay <= fll - 4: grow the frame first, shrink it last */
		cis_rw(a->fd, cis_addr, 0x0340, 1, &f);
	cis_rw(a->fd, cis_addr, 0x0202, 1, &l);
	cis_rw(a->fd, cis_addr, 0x0204, 1, &g);
	if (fll < a->fll)
		cis_rw(a->fd, cis_addr, 0x0340, 1, &f);
	a->fll = fll;
}
static int ae_init(struct ae *a, int bus)
{
	char n[32];
	uint16_t fll = 0;
	snprintf(n, sizeof(n), "/dev/i2c-%d", bus);
	a->fd = open(n, O_RDWR);
	if (a->fd < 0 || cis_rw(a->fd, cis_addr, 0x0340, 0, &fll) < 0 || fll < 16)
		return -1;
	a->base = a->fll = fll;
	a->lines = fll - 4;
	a->gain = 4;
	a->n = 0;
	ae_write(a, fll);
	return 0;
}
static void ae_step(struct ae *a, float gm, float satf)
{
	if (++a->n % 3)
		return;
	float r = AE_TARGET / (gm > 0.5f ? gm : 0.5f);
	if (satf > 0.02f && r > 0.5f)
		r = 0.5f;
	else if (satf <= 0.02f && r > 0.85f && r < 1.15f)
		return;
	r = r < 0.25f ? 0.25f : r > 4 ? 4 : r;
	float t = a->lines * a->gain * r;
	int l1 = a->base - 4, lmax = a->base * AE_FLL_MAX - 4, lines, fll = a->base;
	float gain;
	if (t <= l1) {
		lines = t < 4 ? 4 : (int)t; gain = 1;
	} else if (t <= l1 * 4.0f) {
		lines = l1; gain = t / l1;
	} else if (t <= lmax * 4.0f) {
		lines = (int)(t / 4); gain = 4; fll = lines + 4;
	} else {
		lines = lmax; fll = lmax + 4; gain = t / lmax;
		if (gain > 16) gain = 16;
	}
	if (lines == a->lines && fll == a->fll && fabsf(gain - a->gain) < 0.03f)
		return;
	a->lines = lines;
	a->gain = gain;
	ae_write(a, fll);
}

/*
 * Contrast AF: coarse sweep 0..4000 step 400, fine sweep +-400 step 80 around the best, then lock.
 * Each move waits 2 frames (lens settle + frame latency), then averages 2. Refocus when sharpness stays
 * < 50 % of the locked value for 30 frames.
 */
enum { AF_LOCKED, AF_COARSE, AF_FINE };
struct af { int state, pos, best_pos, lo, hi, step, wait, low, cnt; float best, ref, acc; };
static void af_move(struct af *a, int sfd, int pos)
{
	a->pos = pos;
	a->wait = 2;
	a->cnt = 0;
	a->acc = 0;
	s_ctrl(sfd, CID_ACTUATOR_SET_POSITION, pos, "AF position");
}
static void af_start(struct af *a, int sfd)
{
	a->state = AF_COARSE;
	a->lo = 0; a->hi = 4000; a->step = 400;
	a->best = -1; a->best_pos = 0; a->low = 0;
	af_move(a, sfd, a->lo);
}
static void af_step(struct af *a, int sfd, float focus)
{
	if (a->state == AF_LOCKED) {
		a->low = focus < 0.5f * a->ref ? a->low + 1 : 0;
		if (a->low >= 30) {
			logm("AF: refocus (focus %.4f, locked %.4f)\n", focus, a->ref);
			af_start(a, sfd);
		}
		return;
	}
	if (a->wait > 0) {
		a->wait--;
		return;
	}
	a->acc += focus;	/* average 2 frames per position */
	if (++a->cnt < 2)
		return;
	focus = a->acc / a->cnt;
	logm("AF: pos %d focus %.4f\n", a->pos, focus);
	if (focus > a->best) {
		a->best = focus;
		a->best_pos = a->pos;
	}
	if (a->pos + a->step <= a->hi) {
		af_move(a, sfd, a->pos + a->step);
		return;
	}
	if (a->state == AF_COARSE) {
		a->state = AF_FINE;
		a->lo = a->best_pos - 400 < 0 ? 0 : a->best_pos - 400;
		a->hi = a->best_pos + 400 > 4095 ? 4095 : a->best_pos + 400;
		a->step = 80;
		a->best = -1;
		af_move(a, sfd, a->lo);
		return;
	}
	a->state = AF_LOCKED;
	a->ref = a->best;
	a->low = 0;
	af_move(a, sfd, a->best_pos);
	logm("AF: locked at %d (focus %.4f)\n", a->best_pos, a->best);
}

/* ---- live preview: continuous stream, 1/4-scale RGB to /dev/shm/t2s-cam.rgb ---- */
static volatile sig_atomic_t stop_req;
static void on_sig(int s) { (void)s; stop_req = 1; }

static const char *pv_out = "/dev/shm/t2s-cam.rgb";
/*
 * Defective pixel correction inside one colour of a 4x4 block: a single sample further than DPC_T above
 * the second highest (hot) or below the second lowest (dead) is replaced by that neighbour. Returns the sum.
 */
#define DPC_T 40	/* 10-bit units; noise at 16x is ~5-8, real edges have >= 2 samples on each side */
static inline unsigned dpc_sum(unsigned *v, int n)
{
	unsigned s = 0, h1 = 0, h2 = 0, l1 = 1023, l2 = 1023;
	for (int i = 0; i < n; i++) {
		unsigned x = v[i];
		s += x;
		/* branch-free top-2 / bottom-2 (noise makes branches unpredictable) */
		unsigned mn = x < h1 ? x : h1, mx = x > l1 ? x : l1;
		h2 = mn > h2 ? mn : h2;
		h1 = x > h1 ? x : h1;
		l2 = mx < l2 ? mx : l2;
		l1 = x < l1 ? x : l1;
	}
	if (h1 > h2 + DPC_T) s -= h1 - h2;	/* hot: count it as the second highest */
	if (l1 + DPC_T < l2) s += l2 - l1;	/* dead: count it as the second lowest */
	return s;
}

static double t_bin, t_render, t_write, t_bin_busy_max, t_ren_busy_max;
static double ms_since(struct timespec *t0)
{
	struct timespec t1;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	double d = (t1.tv_sec - t0->tv_sec) * 1e3 + (t1.tv_nsec - t0->tv_nsec) / 1e6;
	*t0 = t1;
	return d;
}

#define PV_THREADS 8
#define FB 2
struct pv_job {
	const uint8_t *src;
	size_t stride;
	unsigned w, ow, oh, y_lo, y_hi, x0, y0, bw, bh;
	int u16, rot, mirror;
	int16_t *cur;
	float *blk;
	uint8_t *rgb;
	uint8_t (*lut)[4096];
	uint64_t sum[3], sat;
	double busy;	/* ms of work inside the thread (profiling) */
	atomic_uint *next;	/* shared chunk counter: big cores take more chunks than little ones */
	unsigned chunk, rows;
};

/* pass 1: bin 4x4 blocks with defective pixel correction, stats, focus blocks (rows y_lo..y_hi) */
static void *pv_bin(void *arg)
{
	struct pv_job *j = arg;
	struct timespec tb0;
	clock_gettime(CLOCK_MONOTONIC, &tb0);
	uint8_t row[4][16384] __attribute__((aligned(8)));
	size_t rb = j->u16 ? (size_t)j->w * 2 : (size_t)j->w * 5 / 4;
	for (;;) {
	unsigned c0 = atomic_fetch_add(j->next, 1) * j->chunk;
	if (c0 >= j->rows) break;
	unsigned c1 = c0 + j->chunk < j->rows ? c0 + j->chunk : j->rows;
	for (unsigned y = c0; y < c1; y++) {
		for (int r = 0; r < 4; r++)
			memcpy(row[r], j->src + (size_t)(4 * y + r) * j->stride, rb);
		for (unsigned x = 0; x < j->ow; x++) {
			unsigned p[4][4];	/* [row][col] of the 4x4 block, 10-bit */
			for (int r = 0; r < 4; r++) {
				if (j->u16) {	/* 16-bit LE unpacked (GW2 path) */
					const uint16_t *a = (const uint16_t *)row[r] + 4 * x;
					for (int k = 0; k < 4; k++) p[r][k] = a[k] & 1023;
				} else {	/* CSIS U10BIT_PACK: LSB-first 10-bit stream, 4 px in 5 bytes */
					const uint8_t *a = row[r] + 5 * x;
					uint64_t v = a[0] | (uint64_t)a[1] << 8 | (uint64_t)a[2] << 16 |
						(uint64_t)a[3] << 24 | (uint64_t)a[4] << 32;
					for (int k = 0; k < 4; k++) p[r][k] = (v >> (10 * k)) & 1023;
				}
			}
			/* GRBG: even rows G R G R, odd rows B G B G; x4 = sum of 4 R/B or sum of 8 G / 2 */
			unsigned vr[4] = { p[0][1], p[0][3], p[2][1], p[2][3] };
			unsigned vb[4] = { p[1][0], p[1][2], p[3][0], p[3][2] };
			unsigned vg[8] = { p[0][0], p[0][2], p[1][1], p[1][3], p[2][0], p[2][2], p[3][1], p[3][3] };
			unsigned R = dpc_sum(vr, 4), B = dpc_sum(vb, 4), G = (dpc_sum(vg, 8) + 1) / 2;
			j->sum[0] += R; j->sum[1] += G; j->sum[2] += B;
			j->sat += G >= 4000;
			if (y >= j->y0 && y < j->y0 + FB * j->bh && x >= j->x0 && x < j->x0 + FB * j->bw)
				j->blk[(y - j->y0) / FB * j->bw + (x - j->x0) / FB] += G / 4.0f;
			int16_t *c = j->cur + 3 * ((size_t)y * j->ow + x);
			c[0] = R; c[1] = G; c[2] = B;
		}
	}
	}
	j->busy = ms_since(&tb0);
	return NULL;
}

/* pass 2: chroma denoise (R-G, B-G averaged 3x3) + LUT + rotation, in destination order (rows y_lo..y_hi
 * of the rotated image: sequential writes; the 3x3 source reads stay cache-local column to column) */
static void *pv_render(void *arg)
{
	struct pv_job *j = arg;
	struct timespec tb0;
	clock_gettime(CLOCK_MONOTONIC, &tb0);
	unsigned ow = j->ow, oh = j->oh, rot90 = j->rot == 90 || j->rot == 270;
	unsigned dw = rot90 ? oh : ow;
	for (;;) {
	unsigned c0 = atomic_fetch_add(j->next, 1) * j->chunk;
	if (c0 >= j->rows) break;
	unsigned c1 = c0 + j->chunk < j->rows ? c0 + j->chunk : j->rows;
	for (unsigned dy = c0; dy < c1; dy++)
		for (unsigned dx = 0; dx < dw; dx++) {
			unsigned sx, y, x;
			switch (j->rot) {
			case 90:  y = oh - 1 - dx; sx = dy; break;
			case 180: sx = ow - 1 - dx; y = oh - 1 - dy; break;
			case 270: y = dx; sx = ow - 1 - dy; break;
			default:  sx = dx; y = dy;
			}
			x = j->mirror ? ow - 1 - sx : sx;
			int cr = 0, cb = 0, nn = 0;
			if (y > 0 && y + 1 < oh && x > 0 && x + 1 < ow) {	/* interior: no bounds checks */
				for (int k = -1; k <= 1; k++) {
					const int16_t *q = j->cur + 3 * ((size_t)(y + k) * ow + x - 1);
					cr += q[0] - q[1] + q[3] - q[4] + q[6] - q[7];
					cb += q[2] - q[1] + q[5] - q[4] + q[8] - q[7];
				}
				nn = 9;
			} else for (int k = -1; k <= 1; k++) {
				int yy = (int)y + k;
				if (yy < 0 || yy >= (int)oh) continue;
				for (int di = -1; di <= 1; di++) {
					int xx = (int)x + di;
					if (xx < 0 || xx >= (int)ow) continue;
					const int16_t *q = j->cur + 3 * ((size_t)yy * ow + xx);
					cr += q[0] - q[1];
					cb += q[2] - q[1];
					nn++;
				}
			}
			int g = j->cur[3 * ((size_t)y * ow + x) + 1];
			int tr = g + cr / nn, tg = g > 4095 ? 4095 : g, tb = g + cb / nn;
			tr = tr < 0 ? 0 : tr > 4095 ? 4095 : tr;
			tb = tb < 0 ? 0 : tb > 4095 ? 4095 : tb;
			uint8_t *d = j->rgb + 3 * ((size_t)dy * dw + dx);
			d[0] = j->lut[0][tr];
			d[1] = j->lut[1][tg];
			d[2] = j->lut[2][tb];
		}
	}
	j->busy = ms_since(&tb0);
	return NULL;
}

/*
 * 1/4-scale RGB preview. Bayer GRBG (3J1 and GW2 cis bayer_order GR_BG). Each output pixel bins its whole
 * 4x4 sensor block (4 R, 8 G, 4 B: one 5-byte packed group or 4 u16 per row), values kept x4 (12-bit,
 * black 256), hot/dead pixels corrected per colour (dpc_sum). Then chroma denoise: R-G and B-G averaged
 * over 3x3, luma (G) untouched. No temporal filtering (it ghosted at edges). Both passes use PV_THREADS
 * threads over row bands. rot 0/90/180/270 clockwise, mirror before rotate.
 */
static void preview_frame(const uint8_t *src, unsigned w, unsigned h, size_t stride, int u16, int rot, int mirror,
	float *wb, float *scale, float scale_max, float *gmean, float *satf, float *focus)
{
	static uint8_t *rgb, *out;
	static int16_t *cur;	/* binned R,G,B x4 per output pixel */
	static uint8_t lut[3][4096];
	static float blk[512 * 512];
	unsigned ow = w / 4, oh = h / 4;
	uint64_t sum[3] = { 0, 0, 0 }, sat = 0;
	if (!rgb) {
		rgb = malloc((size_t)ow * oh * 3);
		out = malloc(8 + (size_t)ow * oh * 3);
		cur = malloc((size_t)ow * oh * 3 * sizeof(*cur));
	}
	for (int c = 0; c < 3; c++)
		for (int v = 0; v < 4096; v++) {
			float f = (v - 256) * wb[c] * *scale / (4 * 959.0f);
			f = f < 0 ? 0 : f > 1 ? 1 : f;
			lut[c][v] = (uint8_t)(powf(f, 1 / 2.2f) * 255 + 0.5f);
		}
	unsigned x0 = ow / 3, y0 = oh / 3, bw = ow / 3 / FB, bh = oh / 3 / FB;
	if (bw > 512) bw = 512;
	if (bh > 512) bh = 512;
	memset(blk, 0, sizeof(float) * bw * bh);

	struct pv_job jobs[PV_THREADS];
	pthread_t th[PV_THREADS];
	pthread_attr_t ta;
	pthread_attr_init(&ta);
	pthread_attr_setstacksize(&ta, 1 << 20);	/* musl default 128 KiB; pv_bin keeps 64 KiB of rows */
	atomic_uint next_bin = 0, next_ren = 0;
	for (int t = 0; t < PV_THREADS; t++) {
		struct pv_job *j = &jobs[t];
		memset(j, 0, sizeof(*j));
		j->src = src; j->stride = stride; j->w = w; j->ow = ow; j->oh = oh;
		j->next = &next_bin; j->chunk = 8; j->rows = oh;	/* even chunks: focus blocks never straddle */
		j->x0 = x0; j->y0 = y0; j->bw = bw; j->bh = bh;
		j->u16 = u16; j->rot = rot; j->mirror = mirror;
		j->cur = cur; j->blk = blk; j->rgb = rgb; j->lut = lut;
	}
	struct timespec tt;
	clock_gettime(CLOCK_MONOTONIC, &tt);
	for (int t = 0; t < PV_THREADS; t++)
		pthread_create(&th[t], &ta, pv_bin, &jobs[t]);
	for (int t = 0; t < PV_THREADS; t++) {
		pthread_join(th[t], NULL);
		for (int c = 0; c < 3; c++) sum[c] += jobs[t].sum[c];
		sat += jobs[t].sat;
	}
	t_bin += ms_since(&tt);
	for (int t = 0; t < PV_THREADS; t++) if (jobs[t].busy > t_bin_busy_max) t_bin_busy_max = jobs[t].busy;
	unsigned dh = (rot == 90 || rot == 270) ? ow : oh;
	for (int t = 0; t < PV_THREADS; t++) {
		jobs[t].next = &next_ren; jobs[t].chunk = 16; jobs[t].rows = dh;
		pthread_create(&th[t], &ta, pv_render, &jobs[t]);
	}
	for (int t = 0; t < PV_THREADS; t++)
		pthread_join(th[t], NULL);
	pthread_attr_destroy(&ta);
	t_render += ms_since(&tt);
	for (int t = 0; t < PV_THREADS; t++) if (jobs[t].busy > t_ren_busy_max) t_ren_busy_max = jobs[t].busy;
	/* gray-world WB and auto brightness (mean -> ~18% linear), smoothed; m[] in 10-bit units */
	float n = (float)ow * oh, m[3];
	for (int c = 0; c < 3; c++) { m[c] = sum[c] / n / 4 - 64; if (m[c] < 0.05f) m[c] = 0.05f; }
	for (int c = 0; c < 3; c++) wb[c] = 0.8f * wb[c] + 0.2f * (m[1] / m[c]);
	float tgt = 0.18f * 959 / m[1];
	if (tgt > scale_max) tgt = scale_max;
	*gmean = m[1];
	/* Tenengrad-like: mean squared block gradient / (block mean above black)^2 */
	{
		double fs = 0;
		float bm = (m[1] + 64) * FB * FB, bl = 64.0f * FB * FB;
		for (unsigned j = 1; j < bh; j++)
			for (unsigned i = 1; i < bw; i++) {
				float c = blk[j * bw + i], gx = c - blk[j * bw + i - 1], gy = c - blk[(j - 1) * bw + i];
				fs += gx * gx + gy * gy;
			}
		float d = bm - bl;
		*focus = (bw > 1 && bh > 1 && d > 0) ? (float)(fs / ((bw - 1) * (bh - 1)) / (d * d)) : 0;
	}
	*satf = sat / n;
	*scale = 0.7f * *scale + 0.3f * tgt;
	uint32_t hdr[2] = { (rot == 90 || rot == 270) ? oh : ow, (rot == 90 || rot == 270) ? ow : oh };
	memcpy(out, hdr, 8);
	memcpy(out + 8, rgb, (size_t)ow * oh * 3);
	char tmp[256];
	snprintf(tmp, sizeof(tmp), "%s.tmp", pv_out);
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		if (write(fd, out, 8 + (size_t)ow * oh * 3) < 0) logm("preview write: %s\n", strerror(errno));
		fchmod(fd, 0644);
		close(fd);
		rename(tmp, pv_out);	/* t2s-camd watches IN_MOVED_TO */
	}
	t_write += ms_since(&tt);
}

/* the front AF actuator (i2c-5) needs its pins muxed before a 3J1 S_INPUT, else its init NACKs */
static void i2con(int bus)
{
	char v[16];
	if (bus < 0)
		return;
	int fd = open("/sys/module/t2s_csis_clr/parameters/i2con", O_WRONLY);
	snprintf(v, sizeof(v), "%d", bus);
	if (fd < 0 || write(fd, v, strlen(v)) < 0) logm("i2con %d: %s\n", bus, strerror(errno));
	if (fd >= 0) close(fd);
}

static void usage(void)
{
	fprintf(stderr,
		"iscap -d dev -p position -W sw -H sh [-w vw -h vh] [-s scenario] [-x exmode]\n"
		"      [-n bufs] [-S stage] [-o outprefix] [-F 10P|16|10]\n"
		"      [-a auxdev,auxpos] [-U] [-I instant_frames(1..8, default 3)] [-C] [-G again,dgain (1000=1x)]\n"
		"      [-E coarse_lines|auto (-1 = fll-4, 0 = read only, auto = AE in -P preview) [-B i2c bus, default 12 = 3J1] [-A addr, default 0x10; GW2: -B 11 -A 0x2d]]\n"
		"      [-P preview_secs (0 = until SIGINT/SIGTERM; RGB to -O path, default /dev/shm/t2s-cam.rgb) [-R 0|90|180|270] [-M 0|1 mirror] [-K afbus: contrast AF, afbus >= 0 = select on_i2c on that bus first (front 5), -1 = none] [-J bus: only select on_i2c on that bus before S_INPUT (tele: 5, its 3J1 aux has the AF actuator)]]\n"
		"-C: clear stale WDMA0 INT_SRC via t2s_csis_clr.ko right before S_STREAM\n"
		"-a: second sensor opened + S_INPUT (VISION) and held: makes core->sensor_map 2-bit so the\n"
		"    stand-alone DVFS path skips is_hw_dvfs_get_hf (NULL is_region deref, crash-1). -U: skip guard\n"
		"stages: 1 open 2 s_input 3 s_fmt 4 reqbufs 5 streamon 6 qbuf 7 sensor-on/capture\n");
	exit(2);
}

int main(int argc, char **argv)
{
	int dev = -1, pos = -1, scen = 1, exmode = -1, nbuf = 3, stage = 7;
	int adev = -1, apos = -1, unsafe = 0, afd = -1, sfd = -1, vfd = -1, instant = 3, csisclr = 0, again = 0, dgain = 0, expo = 0, ebus = -1, afbus = -2, i2cbus = -1, pvsecs = 0, pvrot = 90, pvmirror = 1, fps = 0;
	unsigned sw = 0, sh = 0, vw = 0, vh = 0;
	const char *out = "/tmp/cam/out/frame";
	uint32_t vfmt = V4L2_PIX_FMT_SBGGR10P;
	int opt;

	while ((opt = getopt(argc, argv, "d:p:W:H:w:h:s:x:n:S:o:F:qa:UI:CG:E:B:P:R:M:A:f:O:K:J:")) != -1) {
		switch (opt) {
		case 'd': dev = atoi(optarg); break;
		case 'p': pos = atoi(optarg); break;
		case 'W': sw = atoi(optarg); break;
		case 'H': sh = atoi(optarg); break;
		case 'w': vw = atoi(optarg); break;
		case 'h': vh = atoi(optarg); break;
		case 's': scen = atoi(optarg); break;
		case 'x': exmode = atoi(optarg); break;
		case 'n': nbuf = atoi(optarg); break;
		case 'S': stage = atoi(optarg); break;
		case 'o': out = optarg; break;
		case 'q': verbose = 0; break;
		case 'a': if (sscanf(optarg, "%d,%d", &adev, &apos) != 2) usage(); break;
		case 'U': unsafe = 1; break;
		case 'I': instant = atoi(optarg); break;
		case 'C': csisclr = 1; break;
		case 'E': expo = strcmp(optarg, "auto") ? atoi(optarg) : -2; if (ebus < 0) ebus = 12; break;
		case 'B': ebus = atoi(optarg); break;
		case 'A': cis_addr = strtoul(optarg, NULL, 0); break;
		case 'f': fps = atoi(optarg); break;
		case 'P': pvsecs = atoi(optarg); if (pvsecs == 0) pvsecs = -1; break;
		case 'O': pv_out = optarg; break;
		case 'K': afbus = atoi(optarg); if (afbus >= 0) i2cbus = afbus; break;
		case 'J': i2cbus = atoi(optarg); break;
		case 'R': pvrot = atoi(optarg); break;
		case 'M': pvmirror = atoi(optarg); break;
		case 'G': if (sscanf(optarg, "%d,%d", &again, &dgain) != 2) usage(); break;
		case 'F':
			if (!strcmp(optarg, "10P")) vfmt = V4L2_PIX_FMT_SBGGR10P;
			else if (!strcmp(optarg, "16")) vfmt = V4L2_PIX_FMT_SBGGR16;
			else if (!strcmp(optarg, "10")) vfmt = V4L2_PIX_FMT_SBGGR10;
			else usage();
			break;
		default: usage();
		}
	}
	if (dev < 0 || dev > 5 || pos < 0 || !sw || !sh || nbuf < 1 || nbuf > MAXBUF)
		usage();
	if (!vw) vw = sw;
	if (!vh) vh = sh;

	size_t vstride;
	if (vfmt == V4L2_PIX_FMT_SBGGR16) vstride = (size_t)vw * 2;
	else vstride = ((size_t)vw * 5 / 4 + 15) & ~(size_t)15;
	size_t vimg = vstride * vh;
	/* leader image plane is never written by HW in the sensor M2M group */
	const unsigned lw = 64, lh = 64;
	size_t limg = ((size_t)lw * 5 / 4 + 15) / 16 * 16 * lh;

	char sname[32], vname[32];
	snprintf(sname, sizeof(sname), "/dev/video%d", 101 + dev);
	snprintf(vname, sizeof(vname), "/dev/video%d", 210 + 4 * dev);
	logm("sensor=%s vc0=%s pos=%d scen=%d sensor=%ux%u vc0=%ux%u fmt=%.4s stride=%zu img=%zu stage=%d\n",
		sname, vname, pos, scen, sw, sh, vw, vh, (char *)&vfmt, vstride, vimg, stage);

	ion_fd = open("/dev/ion", O_RDONLY | O_CLOEXEC);
	if (ion_fd < 0) { perror("/dev/ion"); return 1; }

	/* aux first: devicemgr_open takes the first ischain not yet OPEN (set at S_INPUT) */
	if (adev >= 0) {
		char aname[32];
		snprintf(aname, sizeof(aname), "/dev/video%d", 101 + adev);
		int t2 = open(aname, O_RDWR | O_NONBLOCK);
		if (t2 < 0) { logm("open aux %s: %s\n", aname, strerror(errno)); goto close_s; }
		afd = dup2(t2, 61);
		close(t2);
		uint32_t ain = (1u << 26) | ((uint32_t)apos << 16) | ((uint32_t)(VID_SS0VC0 + 4 * adev) << 8) | (1u << 4) | 1u;
		logm("aux %s S_INPUT 0x%08x\n", aname, ain);
		i2con(i2cbus);
		if (xioctl(afd, VIDIOC_S_INPUT, &ain, "S_INPUT aux") < 0) goto close_s;
	}

	/* sensor first (sets device->instance), then VC0; move sensor fd high so exit closes VC0 first */
	sfd = open(sname, O_RDWR | O_NONBLOCK);
	if (sfd < 0) { logm("open %s: %s\n", sname, strerror(errno)); goto close_s; }
	int t = dup2(sfd, 60);
	close(sfd);
	sfd = t;
	vfd = open(vname, O_RDWR | O_NONBLOCK);
	if (vfd < 0) { logm("open %s: %s\n", vname, strerror(errno)); goto close_s; }
	logm("opened sensor fd=%d vc0 fd=%d\n", sfd, vfd);

	/* no QUERYCAP: v4l_querycap WARNs on these nodes (device_caps mismatch) */
	if (stage < 2) goto close_v;

	uint32_t vid_ldr = VID_SS0 + dev;
	uint32_t vid_vc0 = VID_SS0VC0 + 4 * dev;
	uint32_t input = ((uint32_t)scen << 26) | (0u << 24) | ((uint32_t)pos << 16) |
		(vid_vc0 << 8) | (1u << 4) | 1u;
	logm("S_INPUT value 0x%08x (scen %d stream 0 pos %d vindex %u intype 1 leader 1)\n",
		input, scen, pos, vid_vc0);
	i2con(i2cbus);
	if (xioctl(sfd, VIDIOC_S_INPUT, &input, "S_INPUT sensor") < 0) goto close_v;
	if (stage < 3) goto close_v;

	if (fps > 0) {
		struct v4l2_streamparm sp;
		memset(&sp, 0, sizeof(sp));
		sp.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
		sp.parm.capture.timeperframe.numerator = 1;
		sp.parm.capture.timeperframe.denominator = fps;
		if (xioctl(sfd, VIDIOC_S_PARM, &sp, "S_PARM fps") < 0) goto close_v;
	}
	if (exmode >= 0 && s_ctrl(sfd, CID_SENSOR_SET_EXTENDEDMODE, exmode, "EXTENDEDMODE") < 0)
		goto close_v;
	if (s_ctrl(sfd, CID_IS_S_SENSOR_SIZE, (sw << 16) | sh, "S_SENSOR_SIZE") < 0) goto close_v;
	if (s_fmt(sfd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_PIX_FMT_SBGGR10P, lw, lh, "S_FMT sensor") < 0)
		goto close_v;
	if (s_fmt(vfd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, vfmt, vw, vh, "S_FMT vc0") < 0)
		goto close_v;
	usleep(300000);	/* CIS mode change runs in a work item after S_FMT */
	if (stage < 4) goto close_v;

	struct ionbuf limgb[MAXBUF], lmeta[MAXBUF], vimgb[MAXBUF], vmeta[MAXBUF];
	int nl = reqbufs(sfd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, nbuf, "REQBUFS sensor");
	int nv = reqbufs(vfd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, nbuf, "REQBUFS vc0");
	if (nl < 1 || nv < 1) goto free_bufs;
	logm("buffers: leader %d vc0 %d\n", nl, nv);
	for (int i = 0; i < nl; i++)
		if (ion_alloc(&limgb[i], limg, 0) || ion_alloc(&lmeta[i], META_SIZE, 0)) goto free_bufs;
	for (int i = 0; i < nv; i++) {
		/*
		 * 16 lines of slack: a DMA overrun (e.g. GW2 writes 16-bit lines into a packed-stride buffer,
		 * crash-4) lands in our own buffer (0xA5 fill shows its extent) instead of a SysMMU fault panic.
		 */
		if (ion_alloc(&vimgb[i], vimg + 16 * vstride, pvsecs != 0) || ion_alloc(&vmeta[i], META_SIZE, 0)) goto free_bufs;
		dmabuf_sync(vimgb[i].fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
		memset(vimgb[i].va, 0xA5, vimgb[i].len);
		dmabuf_sync(vimgb[i].fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);	/* flush before the DMA */
		memset(vmeta[i].va, 0, META_SIZE);
	}
	for (int i = 0; i < nl; i++) {
		struct camera2_shot_ext *se = lmeta[i].va;
		memset(se, 0, META_SIZE);
		se->shot.magicNumber = SHOT_MAGIC_NUMBER;
		se->shot.ctl.request.frameCount = i + 1;
		se->shot.dm.request.frameCount = i + 1;
		/* leader.request = 0: skips the logical-node subbuf mapping in is_queue_buffer_prepare */
		se->node_group.leader.vid = vid_ldr;
		se->node_group.leader.request = 0;
		se->node_group.leader.input.cropRegion[2] = sw;
		se->node_group.leader.input.cropRegion[3] = sh;
		se->node_group.leader.output.cropRegion[2] = sw;
		se->node_group.leader.output.cropRegion[3] = sh;
		se->node_group.capture[0].vid = vid_vc0;
		se->node_group.capture[0].request = 1;
		se->node_group.capture[0].input.cropRegion[2] = vw;
		se->node_group.capture[0].input.cropRegion[3] = vh;
		se->node_group.capture[0].output.cropRegion[2] = vw;
		se->node_group.capture[0].output.cropRegion[3] = vh;
		se->node_group.capture[0].pixelformat = vfmt;
		se->node_group.capture[0].width = vw;
		se->node_group.capture[0].height = vh;
		se->node_group.capture[0].buf.length = 2;
	}
	if (stage < 5) goto free_bufs;

	/* STREAMON before QBUF: group semaphores are initialised in is_group_start (sensor back_start) */
	int vtype = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, ltype = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	int von = 0, lon = 0, son = 0;
	if (xioctl(vfd, VIDIOC_STREAMON, &vtype, "STREAMON vc0") < 0) goto stop;
	von = 1;
	if (xioctl(sfd, VIDIOC_STREAMON, &ltype, "STREAMON sensor") < 0) goto stop;
	lon = 1;
	if (stage < 6) goto stop;

	for (int i = 0; i < nv; i++)
		if (qbuf(vfd, vtype, i, &vimgb[i], &vmeta[i], vimg, "QBUF vc0") < 0) goto stop;
	for (int i = 0; i < nl; i++)
		if (qbuf(sfd, ltype, i, &limgb[i], &lmeta[i], limg, "QBUF sensor") < 0) goto stop;
	if (stage < 7) goto stop;
	if (afd < 0 && !unsafe) {
		logm("refusing S_STREAM without -a (stand-alone DVFS NULL deref, see README crash-1)\n");
		goto stop;
	}

	/*
	 * Kernel-bounded streaming ("instant" mode, is_sensor_instanton): value = (N << 16) | 1.
	 * The driver counts N frame starts, then calls is_sensor_front_stop itself (or after 3 s).
	 * This keeps CSIS error frames below CSI_ERR_COUNT (10): at 10 the ESD check schedules a
	 * clock dump that faults in cmupmucal (crash-2, crash-3). The ioctl blocks until stopped.
	 * NOT YET RUN ON THE PHONE (testing stopped after crash-3, see README).
	 */
	if (instant < 1 || instant > 8) instant = 3;
	if (csisclr) poke("3");
	if (again > 0) s_ctrl(sfd, CID_SENSOR_SET_ANALOG_GAIN, again, "ANALOG_GAIN");
	if (dgain > 0) s_ctrl(sfd, CID_SENSOR_SET_DIGITAL_GAIN, dgain, "DIGITAL_GAIN");
	if (ebus >= 0) {
		cis_expo(ebus, expo);
		if ((cis_ow != (int)vw || cis_oh != (int)vh) && !unsafe) {
			logm("refusing S_STREAM: sensor output %dx%d != %ux%u\n", cis_ow, cis_oh, vw, vh);
			goto stop;
		}
	}
	if (pvsecs != 0) {
		sigset_t all;
		sigfillset(&all);
		sigprocmask(SIG_UNBLOCK, &all, NULL);	/* a PipeWire parent (t2s-camd) blocks INT/TERM */
		signal(SIGPIPE, SIG_IGN);
		signal(SIGINT, on_sig);
		signal(SIGTERM, on_sig);
		signal(SIGHUP, on_sig);
		float wb[3] = { 1, 1, 1 }, scale = 50, gm = 0, satf = 0, focus = 0;
		double proc_ms = 0, lat_ms = 0, sync_ms = 0;
		struct af af = { AF_LOCKED, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
		int af_on = afbus != -2, af_delay = 15;	/* start AF once AE has settled a bit */
		struct ae ae = { -1, 0, 0, 0, 0, 0 };
		int ae_on = expo == -2 && ebus >= 0 && ae_init(&ae, ebus) == 0;
		if (expo == -2 && !ae_on) logm("preview: AE init failed\n");
		int fc = nl, errs = 0, frames = 0;
		struct timespec t0, t1;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		char pidf[256];
		snprintf(pidf, sizeof(pidf), "%s.pid", pv_out);
		FILE *pf = fopen(pidf, "w");
		if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }
		if (s_ctrl(sfd, CID_IS_S_STREAM, 1, "S_STREAM on") < 0) goto stop;
		son = 1;
		if (ebus >= 0) cis_expo(ebus, 0);
		verbose = 0;
		while (!stop_req) {
			clock_gettime(CLOCK_MONOTONIC, &t1);
			if (pvsecs > 0 && t1.tv_sec - t0.tv_sec >= pvsecs) break;
			struct pollfd pf[2] = { { vfd, POLLIN, 0 }, { sfd, POLLIN | POLLOUT, 0 } };
			int pr = poll(pf, 2, 1000);
			if (pr == 0) { logm("preview: no frame for 1 s\n"); if (++errs >= 3) break; continue; }
			if (pr < 0) continue;
			struct v4l2_buffer b;
			struct v4l2_plane p[2];
			if (pf[1].revents && dqbuf(sfd, ltype, &b, p, "DQBUF sensor") == 0) {
				struct camera2_shot_ext *se = lmeta[b.index].va;
				fc++;
				se->shot.ctl.request.frameCount = fc;
				se->shot.dm.request.frameCount = fc;
				qbuf(sfd, ltype, b.index, &limgb[b.index], &lmeta[b.index], limg, "QBUF sensor");
			}
			if (pf[0].revents && dqbuf(vfd, vtype, &b, p, "DQBUF vc0") == 0) {
				if (b.flags & V4L2_BUF_FLAG_ERROR) {
					logm("preview: error frame (%d)\n", errs + 1);
					if (++errs >= 2) break;
				} else {
					errs = 0;
					struct timespec tp0, tp1;
					clock_gettime(CLOCK_MONOTONIC, &tp0);
					dmabuf_sync(vimgb[b.index].fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);	/* invalidate */
					struct timespec tq0, tq1;
					clock_gettime(CLOCK_MONOTONIC, &tq0);
					preview_frame(vimgb[b.index].va, vw, vh, vstride, vfmt == V4L2_PIX_FMT_SBGGR16, pvrot, pvmirror,
						wb, &scale, ae_on ? 4 : 400, &gm, &satf, &focus);
					clock_gettime(CLOCK_MONOTONIC, &tq1);
					dmabuf_sync(vimgb[b.index].fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
					clock_gettime(CLOCK_MONOTONIC, &tp1);
					sync_ms += (tq0.tv_sec - tp0.tv_sec) * 1e3 + (tq0.tv_nsec - tp0.tv_nsec) / 1e6
						+ (tp1.tv_sec - tq1.tv_sec) * 1e3 + (tp1.tv_nsec - tq1.tv_nsec) / 1e6;
					proc_ms += (tp1.tv_sec - tp0.tv_sec) * 1e3 + (tp1.tv_nsec - tp0.tv_nsec) / 1e6;
					lat_ms += (tp1.tv_sec - b.timestamp.tv_sec) * 1e3 + (tp1.tv_nsec / 1e3 - b.timestamp.tv_usec) / 1e3;
					if (ae_on)
						ae_step(&ae, gm, satf);
					if (af_on && af_delay > 0 && --af_delay == 0)
						af_start(&af, sfd);
					else if (af_on && af_delay == 0)
						af_step(&af, sfd, focus);
					if (ae_on && frames % 30 == 29) {
						uint16_t rl = 0, rg = 0;
						cis_rw(ae.fd, cis_addr, 0x0202, 0, &rl);
						cis_rw(ae.fd, cis_addr, 0x0204, 0, &rg);
						logm("preview: CIS readback coarse %u again 0x%04x\n", rl, rg);
					}
					if (++frames % 30 == 0)
						logm("preview: AF state %d pos %d focus %.4f; proc %.1f ms (sync %.1f bin %.1f render %.1f write %.1f; worst thread bin %.1f render %.1f)\n",
							af.state, af.pos, focus, proc_ms / 30, sync_ms / 30, t_bin / 30, t_render / 30, t_write / 30,
							t_bin_busy_max, t_ren_busy_max), t_bin_busy_max = t_ren_busy_max = 0,
						proc_ms = lat_ms = sync_ms = t_bin = t_render = t_write = 0,
						logm("preview: %d frames, g %.0f sat %.3f expo %d/%d (%.1f ms, %.1f fps) again %.2fx scale %.2f wb %.2f %.2f %.2f\n",
							frames, gm, satf, ae.lines, ae.fll, ae.base ? ae.lines * 33.33f / ae.base : 0,
							ae.fll ? 30.0f * ae.base / ae.fll : 0,
							ae.gain, scale, wb[0], wb[1], wb[2]);
				}
				qbuf(vfd, vtype, b.index, &vimgb[b.index], &vmeta[b.index], vimg, "QBUF vc0");
			}
		}
		verbose = 1;
		logm("preview: stop (%d frames, req %d)\n", frames, (int)stop_req);
		if (ae.fd >= 0)
			close(ae.fd);
		unlink(pidf);
		goto stop;
	}
	s_ctrl(sfd, CID_IS_S_STREAM, (instant << 16) | 1, "S_STREAM instant on");
	son = 1;
	if (csisclr) poke("1");
	if (ebus >= 0) cis_expo(ebus, 0);
	g_ctrl(sfd, CID_IS_G_MIPI_ERR, "G_MIPI_ERR");

	int got = 0;
	for (int n = 0; n < nv; n++) {
		struct v4l2_buffer b;
		struct v4l2_plane p[2];
		if (dqbuf(vfd, vtype, &b, p, "DQBUF vc0") < 0)
			break;
		logm("  vc0 idx %u flags 0x%x bytesused %u seq %u\n", b.index, b.flags, p[0].bytesused, b.sequence);
		struct camera2_stream *st = vmeta[b.index].va;
		logm("  vc0 stream meta: fcount %u rcount %u findex %u fvalid %u\n",
			st->fcount, st->rcount, st->findex, st->fvalid);
		stats(vimgb[b.index].va, vimg, "vc0 image");
		{
			const uint8_t *va = vimgb[b.index].va;
			size_t e = vimgb[b.index].len;
			while (e > 0 && va[e - 1] == 0xA5) e--;
			logm("  vc0 last written byte at %zu (expected end %zu, %.2f lines of stride %zu)%s\n",
				e, vimg, (double)e / vstride, vstride, e > vimg ? "  OVERRUN" : "");
		}
		char fn[256];
		snprintf(fn, sizeof(fn), "%s_%d%s.raw", out, got,
			(b.flags & V4L2_BUF_FLAG_ERROR) ? "_err" : "");
		FILE *f = fopen(fn, "wb");
		if (f) {
			fwrite(vimgb[b.index].va, 1, vimg, f);
			fclose(f);
			logm("  wrote %s (%ux%u stride %zu fmt %.4s)\n", fn, vw, vh, vstride, (char *)&vfmt);
		}
		got++;
	}

stop:
	if (son)
		s_ctrl(sfd, CID_IS_S_STREAM, 0, "S_STREAM off");
	if (lon)
		xioctl(sfd, VIDIOC_STREAMOFF, &ltype, "STREAMOFF sensor");
	if (von)
		xioctl(vfd, VIDIOC_STREAMOFF, &vtype, "STREAMOFF vc0");
free_bufs:
	reqbufs(vfd, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE, 0, "REQBUFS vc0 0");
	reqbufs(sfd, V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, 0, "REQBUFS sensor 0");
close_v:
	logm("close vc0\n");
	if (vfd >= 0)
		close(vfd);
close_s:
	logm("close sensor\n");
	if (sfd >= 0)
		close(sfd);
	if (afd >= 0) {
		logm("close aux\n");
		close(afd);
	}
	logm("done\n");
	return 0;
}
