/* Optional private-session diagnostic, included only in a separate v9 build.
 * No GPU commands are added. Read a bounded set of render targets after their
 * fragment fence. Never use this for a performance measurement. */
#include "panvk_device_memory.h"
#include "pan_tiling.h"
#include <math.h>
#include <sys/stat.h>

struct lab_capture_slot {
   struct pan_kmod_bo *bo;
   enum pipe_format format;
   uint64_t offset, size, modifier;
   unsigned width, height, stride, slot;
};

struct lab_capture {
   unsigned index, count;
   struct lab_capture_slot slots[PAN_MAX_RTS + 1];
};

void
panvk_v9_lab_capture_prepare(struct panvk_cmd_buffer *cmdbuf,
                            struct panvk_batch *batch,
                            const struct pan_fb_store *store)
{
   const char *dir = getenv("PANVK_LAB_CAPTURE_DIR");
   const char *display = getenv("DISPLAY");
   char name[1024];
   if (!dir || !display || strcmp(display, ":2") ||
       pan_kmod_dev_is_kbase(to_panvk_device(cmdbuf->vk.base.device)->kmod.dev))
      return;
   snprintf(name, sizeof(name), "%s/trigger", dir);
   struct stat trig;
   if (stat(name, &trig))
      return;
   /* A new trigger file (other inode or mtime) starts a new capture round. */
   static uint64_t trigger_id;
   static int index;
   static uint64_t last_signature;
   uint64_t tid = ((uint64_t)trig.st_ino << 32) ^ (uint64_t)trig.st_mtime;
   if (p_atomic_xchg(&trigger_id, tid) != tid) {
      p_atomic_set(&index, 0);
      p_atomic_set(&last_signature, 0);
   }
   /* Log every pass while triggered: each RT slot, whether a view is bound and whether it is stored. */
   {
      static int pass;
      char line[1024];
      int n = snprintf(line, sizeof(line), "[LABPASS] pass=%d", p_atomic_inc_return(&pass));
      for (unsigned i = 0; i < PAN_MAX_RTS && n < (int)sizeof(line) - 80; i++) {
         const struct pan_fb_store_target *t = &store->rts[i];
         if (!t->iview && !t->store)
            continue;
         n += snprintf(line + n, sizeof(line) - n, " rt%u=%s:%s", i,
                       t->iview ? util_format_short_name(t->iview->format) : "noview",
                       t->store ? "store" : "nostore");
      }
      if (store->zs.iview)
         n += snprintf(line + n, sizeof(line) - n, " zs=%s:%s", util_format_short_name(store->zs.iview->format),
                       store->zs.store ? "store" : "nostore");
      fprintf(stderr, "%s\n", line);
   }
   /* A barrier may split every mesh of the depth prepass into a batch. Save
    * the bounded budget for color passes, and skip adjacent uses of the same
    * attachment set so that later lighting/postprocessing targets are seen. */
   bool color = false;
   uint64_t signature = 0x123456789abcdefull;
   for (unsigned i = 0; i < PAN_MAX_RTS; i++) {
      const struct pan_fb_store_target *t = &store->rts[i];
      if (!t->store || !t->iview)
         continue;
      struct pan_image_plane_ref r = pan_image_view_get_first_plane(t->iview);
      color = true;
      const struct pan_image_plane *plane = r.image->planes[r.plane_idx];
      uint64_t base = plane->base + plane->layout.slices[t->iview->first_level].offset_B;
      signature = (signature << 7) ^ (signature >> 57) ^ base ^
                  (t->iview->first_level << 4) ^ (t->iview->format << 8) ^ i;
   }
   if (!color)
      return;
   const char *min_env = getenv("PANVK_LAB_CAPTURE_MIN_RTS");
   unsigned stored = 0;
   for (unsigned i = 0; i < PAN_MAX_RTS; i++)
      stored += store->rts[i].store && store->rts[i].iview;
   if (min_env && stored < (unsigned)atoi(min_env))
      return;
   if (p_atomic_xchg(&last_signature, signature) == signature)
      return;
   unsigned id = p_atomic_inc_return(&index);
   if (id > 96)
      return;
   struct lab_capture *cap = calloc(1, sizeof(*cap));
   if (!cap)
      return;
   cap->index = id;
   fprintf(stderr, "[LABID] id=%u\n", id);
   for (unsigned i = 0; i <= PAN_MAX_RTS; i++) {
      const struct pan_fb_store_target *target =
         i == PAN_MAX_RTS ? &store->zs : &store->rts[i];
      if (!target->store || !target->iview)
         continue;
      const struct pan_image_view *view = target->iview;
      struct pan_image_plane_ref ref = pan_image_view_get_first_plane(view);
      if (!ref.image || ref.image->props.nr_samples != 1) {
         fprintf(stderr, "[LABSKIP] id=%u slot=%u samples=%u\n", id, i, ref.image ? ref.image->props.nr_samples : 0);
         continue;
      }
      struct panvk_image_plane *vp =
         container_of(ref.image, struct panvk_image_plane, image);
      if (!vp->mem) {
         fprintf(stderr, "[LABSKIP] id=%u slot=%u nomem\n", id, i);
         continue;
      }
      const struct pan_image_plane *plane = ref.image->planes[ref.plane_idx];
      const struct pan_image_slice_layout *slice = &plane->layout.slices[view->first_level];
      unsigned w = u_minify(ref.image->props.extent_px.width, view->first_level);
      unsigned h = u_minify(ref.image->props.extent_px.height, view->first_level);
      if (w > 2048 || h > 2048 || slice->size_B > 16 * 1024 * 1024) {
         fprintf(stderr, "[LABSKIP] id=%u slot=%u size %ux%u %" PRIu64 "\n", id, i, w, h, (uint64_t)slice->size_B);
         continue;
      }
      uint64_t offset = plane->base - vp->mem->addr.dev + slice->offset_B +
                        view->first_layer_or_z_slice * plane->layout.array_stride_B;
      if (offset > vp->mem->bo->size || slice->size_B > vp->mem->bo->size - offset) {
         fprintf(stderr, "[LABSKIP] id=%u slot=%u offset %" PRIu64 " bo %" PRIu64 "\n", id, i, offset,
                 (uint64_t)vp->mem->bo->size);
         continue;
      }
      cap->slots[cap->count++] = (struct lab_capture_slot) {
         .bo = vp->mem->bo, .format = view->format,
         .offset = offset, .size = slice->size_B,
         .modifier = ref.image->props.modifier, .width = w, .height = h,
         .stride = slice->tiled_or_linear.row_stride_B, .slot = i,
      };
   }
   batch->lab_capture = cap;
}

static void
panvk_lab_capture_finish(struct panvk_device *dev, struct panvk_batch *batch,
                         uint32_t sync)
{
   struct lab_capture *cap = batch->lab_capture;
   batch->lab_capture = NULL;
   if (!cap)
      return;
   const char *dir = getenv("PANVK_LAB_CAPTURE_DIR");
   if (pan_kmod_sync_wait(dev->kmod.dev, &sync, 1,
                          os_time_get_absolute_timeout(10 * 1000000000ull), 0, NULL)) {
      fprintf(stderr, "[LABCAPTURE] fence wait failed\n");
      free(cap);
      return;
   }
   for (unsigned i = 0; i < cap->count; i++) {
      const struct lab_capture_slot *s = &cap->slots[i];
      if (s->modifier != DRM_FORMAT_MOD_LINEAR &&
          s->modifier != DRM_FORMAT_MOD_ARM_16X16_BLOCK_U_INTERLEAVED) {
         fprintf(stderr, "[LABCAPTURE] skipped batch=%u slot=%u modifier=0x%" PRIx64 " format=%s\n",
                 cap->index, s->slot, s->modifier, util_format_short_name(s->format));
         continue;
      }
      if (util_format_is_pure_integer(s->format))
         continue;
      void *map = pan_kmod_bo_mmap(s->bo, PROT_READ, MAP_SHARED, NULL);
      if (map == MAP_FAILED)
         continue;
      unsigned stride = s->width * util_format_get_blocksize(s->format);
      void *linear = calloc(s->height, stride);
      uint8_t *rgba = calloc(s->height, s->width * 4);
      float *values = calloc(s->height, s->width * 4 * sizeof(float));
      if (!linear || !rgba || !values) {
         free(linear); free(rgba); free(values); munmap(map, s->bo->size);
         continue;
      }
      const void *src = (const uint8_t *)map + s->offset;
      if (s->modifier == DRM_FORMAT_MOD_LINEAR) {
         for (unsigned y = 0; y < s->height; y++)
            memcpy((uint8_t *)linear + y * stride, (const uint8_t *)src + y * s->stride, stride);
      } else {
         pan_load_tiled_image(linear, src, 0, 0, s->width, s->height,
                               stride, s->stride, s->format, PAN_INTERLEAVE_NONE);
      }
      if (util_format_is_depth_or_stencil(s->format)) {
         for (unsigned y = 0; y < s->height; y++) {
            float *row = values + y * s->width * 4;
            util_format_unpack_z_float(s->format, row, (uint8_t *)linear + y * stride, s->width);
            for (unsigned x = s->width; x-- > 0;) {
               float z = row[x];
               for (unsigned c = 0; c < 4; c++) {
                  row[x * 4 + c] = c == 3 ? 1.0f : z;
                  rgba[(y * s->width + x) * 4 + c] =
                     c == 3 ? 255 : (isfinite(z) ? (uint8_t)(CLAMP(z, 0.0f, 1.0f) * 255) : 0);
               }
            }
         }
      } else {
         util_format_read_4ub(s->format, rgba, s->width * 4, linear, stride,
                              0, 0, s->width, s->height);
         util_format_read_4(s->format, values, s->width * 4 * sizeof(float),
                            linear, stride, 0, 0, s->width, s->height);
      }
      float min[4] = {INFINITY, INFINITY, INFINITY, INFINITY};
      float max[4] = {-INFINITY, -INFINITY, -INFINITY, -INFINITY};
      unsigned nonzero = 0, nonfinite = 0;
      for (unsigned p = 0; p < s->width * s->height; p++) {
         bool nz = false;
         for (unsigned c = 0; c < 4; c++) {
            float v = values[p * 4 + c];
            if (!isfinite(v)) { nonfinite++; continue; }
            min[c] = MIN2(min[c], v); max[c] = MAX2(max[c], v);
            if (c < 3 && fabsf(v) > 0.000001f) nz = true;
         }
         nonzero += nz;
      }
      char file[1024];
      snprintf(file, sizeof(file), "%s/%02u-%u.ppm", dir, cap->index, s->slot);
      FILE *f = fopen(file, "wb");
      if (f) {
         fprintf(f, "P6\n%u %u\n255\n", s->width, s->height);
         for (unsigned p = 0; p < s->width * s->height; p++) fwrite(rgba + p * 4, 1, 3, f);
         fclose(f);
      }
      snprintf(file, sizeof(file), "%s/%02u-%u.raw", dir, cap->index, s->slot);
      f = fopen(file, "wb");
      if (f) { fwrite(linear, stride, s->height, f); fclose(f); }
      fprintf(stderr, "[LABCAPTURE] batch=%u slot=%u format=%s size=%ux%u nonzero=%u nonfinite=%u min=%g,%g,%g,%g max=%g,%g,%g,%g\n",
              cap->index, s->slot, util_format_short_name(s->format), s->width, s->height,
              nonzero, nonfinite, min[0], min[1], min[2], min[3], max[0], max[1], max[2], max[3]);
      free(linear); free(rgba); free(values); munmap(map, s->bo->size);
   }
   free(cap);
}
