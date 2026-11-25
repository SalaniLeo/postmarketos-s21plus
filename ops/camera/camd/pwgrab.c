// Test consumer: pwgrab <node.name> <out.ppm> [frames]  - connect, wait for N frames, save the last as PPM.
#include <stdio.h>
#include <stdlib.h>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>

static struct pw_main_loop *ml;
static struct pw_stream *st;
static struct spa_video_info_raw fmt;
static int want, got;
static const char *out;

static void on_param(void *d, uint32_t id, const struct spa_pod *p)
{
	if (p && id == SPA_PARAM_Format && spa_format_video_raw_parse(p, &fmt) >= 0)
		fprintf(stderr, "format %ux%u fmt %u\n", fmt.size.width, fmt.size.height, fmt.format);
}

static void on_process(void *d)
{
	struct pw_buffer *b = pw_stream_dequeue_buffer(st);
	if (!b)
		return;
	struct spa_data *sd = &b->buffer->datas[0];
	if (sd->data && sd->chunk->size && ++got >= want) {
		FILE *f = fopen(out, "wb");
		fprintf(f, "P6\n%u %u\n255\n", fmt.size.width, fmt.size.height);
		for (uint32_t y = 0; y < fmt.size.height; y++)
			fwrite((uint8_t *)sd->data + sd->chunk->offset + (size_t)y * sd->chunk->stride, 1,
				fmt.size.width * 3, f);
		fclose(f);
		fprintf(stderr, "saved frame %d\n", got);
		pw_main_loop_quit(ml);
	}
	pw_stream_queue_buffer(st, b);
}

static const struct pw_stream_events ev = { PW_VERSION_STREAM_EVENTS, .param_changed = on_param, .process = on_process };

static void on_timeout(void *d, uint64_t n) { fprintf(stderr, "timeout, %d frames\n", got); pw_main_loop_quit(ml); }

int main(int argc, char **argv)
{
	uint8_t buf[512];
	struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
	const struct spa_pod *params[1];

	pw_init(&argc, &argv);
	out = argv[2];
	want = argc > 3 ? atoi(argv[3]) : 10;
	ml = pw_main_loop_new(NULL);
	struct spa_source *t = pw_loop_add_timer(pw_main_loop_get_loop(ml), on_timeout, NULL);
	struct timespec to = { 20, 0 };
	pw_loop_update_timer(pw_main_loop_get_loop(ml), t, &to, NULL, false);
	st = pw_stream_new_simple(pw_main_loop_get_loop(ml), "pwgrab",
		pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
			PW_KEY_MEDIA_ROLE, "Camera", PW_KEY_TARGET_OBJECT, argv[1], NULL), &ev, NULL);
	params[0] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
		SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
		SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
		SPA_FORMAT_VIDEO_format, SPA_POD_Id(SPA_VIDEO_FORMAT_RGB));
	pw_stream_connect(st, PW_DIRECTION_INPUT, PW_ID_ANY,
		PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS, params, 1);
	pw_main_loop_run(ml);
	pw_stream_destroy(st);
	return 0;
}
