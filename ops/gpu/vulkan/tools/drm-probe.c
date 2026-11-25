/* Read-only DRM/Panfrost probe: DRM_IOCTL_VERSION, GET_CAP, PANFROST_GET_PARAM only. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

struct drm_version {
	int version_major, version_minor, version_patchlevel;
	size_t name_len; char *name;
	size_t date_len; char *date;
	size_t desc_len; char *desc;
};
struct drm_get_cap { uint64_t capability, value; };
struct drm_panfrost_get_param { uint32_t param, pad; uint64_t value; };

#define DRM_IOCTL_VERSION _IOWR('d', 0x00, struct drm_version)
#define DRM_IOCTL_GET_CAP _IOWR('d', 0x0c, struct drm_get_cap)
#define DRM_IOCTL_PANFROST_GET_PARAM _IOWR('d', 0x40 + 0x04, struct drm_panfrost_get_param)

static const char *pnames[] = {
	"GPU_PROD_ID", "GPU_REVISION", "SHADER_PRESENT", "TILER_PRESENT", "L2_PRESENT",
	"STACK_PRESENT", "AS_PRESENT", "JS_PRESENT", "L2_FEATURES", "CORE_FEATURES",
	"TILER_FEATURES", "MEM_FEATURES", "MMU_FEATURES", "THREAD_FEATURES", "MAX_THREADS",
	"THREAD_MAX_WORKGROUP_SZ", "THREAD_MAX_BARRIER_SZ", "COHERENCY_FEATURES",
	"TEXTURE_FEATURES0", "TEXTURE_FEATURES1", "TEXTURE_FEATURES2", "TEXTURE_FEATURES3",
	"JS_FEATURES0", "JS_FEATURES1", "JS_FEATURES2", "JS_FEATURES3", "JS_FEATURES4",
	"JS_FEATURES5", "JS_FEATURES6", "JS_FEATURES7", "JS_FEATURES8", "JS_FEATURES9",
	"JS_FEATURES10", "JS_FEATURES11", "JS_FEATURES12", "JS_FEATURES13", "JS_FEATURES14",
	"JS_FEATURES15", "NR_CORE_GROUPS", "THREAD_TLS_ALLOC", "AFBC_FEATURES",
	"SYSTEM_TIMESTAMP", "SYSTEM_TIMESTAMP_FREQUENCY", "ALLOWED_JM_CTX_PRIORITIES",
};

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "/dev/dri/renderD128";
	int fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0) { perror(path); return 1; }

	char name[64] = {0}, date[64] = {0}, desc[128] = {0};
	struct drm_version v = { .name_len = sizeof(name) - 1, .name = name,
		.date_len = sizeof(date) - 1, .date = date, .desc_len = sizeof(desc) - 1, .desc = desc };
	if (ioctl(fd, DRM_IOCTL_VERSION, &v)) perror("VERSION");
	else printf("version %s %d.%d.%d date %s desc %s\n", name, v.version_major,
		    v.version_minor, v.version_patchlevel, date, desc);

	static const struct { uint64_t id; const char *n; } caps[] = {
		{ 0x1, "DUMB_BUFFER" }, { 0x5, "PRIME" }, { 0x6, "TIMESTAMP_MONOTONIC" },
		{ 0x13, "SYNCOBJ" }, { 0x14, "SYNCOBJ_TIMELINE" },
	};
	for (unsigned i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
		struct drm_get_cap c = { .capability = caps[i].id };
		if (ioctl(fd, DRM_IOCTL_GET_CAP, &c)) printf("cap %-20s ERR\n", caps[i].n);
		else printf("cap %-20s %llu\n", caps[i].n, (unsigned long long)c.value);
	}

	for (unsigned p = 0; p < 64; p++) {
		struct drm_panfrost_get_param g = { .param = p };
		const char *n = p < sizeof(pnames) / sizeof(pnames[0]) ? pnames[p] : "?";
		if (ioctl(fd, DRM_IOCTL_PANFROST_GET_PARAM, &g)) {
			if (p < sizeof(pnames) / sizeof(pnames[0])) printf("param %2u %-26s EINVAL\n", p, n);
			continue;
		}
		printf("param %2u %-26s 0x%llx\n", p, n, (unsigned long long)g.value);
	}
	close(fd);
	return 0;
}
