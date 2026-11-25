/* Prints metadata struct layout and ION heaps. Read-only. */
#include <stdio.h>
#include <stddef.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>
#include "ion_uapi.h"
#include "is-metadata-vendor.h"

int main(void)
{
	printf("sizeof shot_ext %zu shot %zu node %zu node_group %zu v4l2_buffer %zu\n",
		sizeof(struct camera2_shot_ext), sizeof(struct camera2_shot),
		sizeof(struct camera2_node), sizeof(struct camera2_node_group),
		sizeof(struct v4l2_buffer));
	printf("off node_group %zu shot %zu magic %zu ctl.req.fc %zu dm.req.fc %zu\n",
		offsetof(struct camera2_shot_ext, node_group),
		offsetof(struct camera2_shot_ext, shot),
		offsetof(struct camera2_shot_ext, shot.magicNumber),
		offsetof(struct camera2_shot_ext, shot.ctl.request.frameCount),
		offsetof(struct camera2_shot_ext, shot.dm.request.frameCount));

	int fd = open("/dev/ion", O_RDONLY | O_CLOEXEC);
	if (fd < 0) { perror("open /dev/ion"); return 1; }
	struct ion_heap_data heaps[32];
	struct ion_heap_query q;
	memset(&q, 0, sizeof(q));
	memset(heaps, 0, sizeof(heaps));
	q.cnt = 32;
	q.heaps = (unsigned long)heaps;
	if (ioctl(fd, ION_IOC_HEAP_QUERY, &q) < 0) { perror("HEAP_QUERY"); return 1; }
	for (unsigned i = 0; i < q.cnt; i++)
		printf("heap %u name=%s type=%u id=%u\n", i, heaps[i].name, heaps[i].type, heaps[i].heap_id);
	close(fd);
	return 0;
}
