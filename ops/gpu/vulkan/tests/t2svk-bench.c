/* Offscreen driver microbenchmarks. Every submitted draw sample checks pixels.
 * Usage: t2svk-bench draw-static[-once]|draw-push[-once]|resubmit [draws=512] [samples=12]
 *        t2svk-bench allocate [bytes=1048576] [samples=12]
 * These timings describe this workload, not a game's FPS or presentation rate.
 */
#define main correctness_main
#include "t2svk-test.c"
#undef main
#include <time.h>
#include <inttypes.h>

static uint64_t now_ns(clockid_t clock)
{
   struct timespec t;
   if (clock_gettime(clock, &t))
      exit(101);
   return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}

int main(int argc, char **argv)
{
   if (argc < 2 || (strcmp(argv[1], "draw-static-once") && strcmp(argv[1], "draw-push-once") &&
                   strcmp(argv[1], "draw-static") &&
                   strcmp(argv[1], "draw-push") && strcmp(argv[1], "resubmit") &&
                   strcmp(argv[1], "allocate")))
      return 2;
   const int allocate = !strcmp(argv[1], "allocate");
   unsigned draws = argc > 2 ? strtoul(argv[2], NULL, 10) : 512;
   if (allocate && argc < 3)
      draws = 1048576;
   unsigned samples = argc > 3 ? strtoul(argv[3], NULL, 10) : 12;
   if (!draws || draws > (allocate ? 33554432 : 20000) || !samples || samples > 10000)
      return 2;
   const int push = !strcmp(argv[1], "draw-push") || !strcmp(argv[1], "draw-push-once");
   const int once = strstr(argv[1], "-once") != NULL;
   const int resubmit = !strcmp(argv[1], "resubmit");
   init();
   if (allocate) {
      for (unsigned sample = 0; sample < samples + 2; sample++) {
         uint64_t cpu0 = now_ns(CLOCK_THREAD_CPUTIME_ID);
         uint64_t t0 = now_ns(CLOCK_MONOTONIC);
         for (unsigned i = 0; i < 16; i++) {
            struct buf b = mkbuf(draws, VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                       VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            volatile unsigned char *p = b.p;
            p[0] = (unsigned char)i;
            p[draws - 1] = (unsigned char)(255 - i);
            if (p[0] != (unsigned char)i || p[draws - 1] != (unsigned char)(255 - i))
               return 1;
            freebuf(&b);
         }
         uint64_t t1 = now_ns(CLOCK_MONOTONIC);
         uint64_t cpu1 = now_ns(CLOCK_THREAD_CPUTIME_ID);
         if (sample >= 2)
            printf("{\"case\":\"allocate\",\"sample\":%u,\"bytes\":%u,"
                   "\"allocations\":16,\"allocate_ns\":%"PRIu64","
                   "\"allocate_cpu_ns\":%"PRIu64"}\n",
                   sample - 2, draws, t1 - t0, cpu1 - cpu0);
      }
      vkDestroyCommandPool(dev, pool, NULL);
      vkDestroyDevice(dev, NULL);
      vkDestroyInstance(inst, NULL);
      return 0;
   }
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = two_tris();
   VkPipeline pipe = mkpipe(g.rp, g.pl,
      push ? full_vert : vbuf_vert, push ? sizeof(full_vert) : sizeof(vbuf_vert),
      color_frag, sizeof(color_frag), push ? NULL : &vin_pos_col, 0);
   VkFence fence;
   VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   CK(vkCreateFence(dev, &fi, NULL, &fence));
   const char *delay = getenv("T2S_BENCH_DELAY_MS");
   if (delay) {
      unsigned ms = strtoul(delay, NULL, 10);
      if (ms > 10000)
         return 2;
      struct timespec pause = { ms / 1000, (long)(ms % 1000) * 1000000 };
      nanosleep(&pause, NULL);
   }
   VkCommandBuffer cb = VK_NULL_HANDLE;
   for (unsigned sample = 0; sample < samples + 2; sample++) {
      if (!resubmit || !cb) {
         if (cb) {
            vkFreeCommandBuffers(dev, pool, 1, &cb);
            CK(vkResetCommandPool(dev, pool, 0));
         }
      }
      uint64_t cpu0 = now_ns(CLOCK_THREAD_CPUTIME_ID);
      uint64_t t0 = now_ns(CLOCK_MONOTONIC);
      if (!resubmit || !cb) {
         if (once) {
            VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
               .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
            CK(vkAllocateCommandBuffers(dev, &ai, &cb));
            VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
               .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
            CK(vkBeginCommandBuffer(cb, &bi));
         } else {
            cb = begin();
         }
         begin_rp(cb, g.rp, g.fb, 0, 0, 1);
         vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
         VkDeviceSize off = 0;
         vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
         for (unsigned i = 0; i < draws; i++) {
            if (push) {
               float pc[8] = { i & 1 ? 1 : 0, i & 1 ? 0 : 1, 0, 1, 0, 0, 0, 0 };
               vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), pc);
            }
            vkCmdDraw(cb, 3, 1, push ? 0 : ((i & 1) ? 3 : 0), 0);
         }
         vkCmdEndRenderPass(cb);
         copy_out(cb, &g.im, &g.rb);
         CK(vkEndCommandBuffer(cb));
      }
      uint64_t t1 = now_ns(CLOCK_MONOTONIC);
      uint64_t cpu1 = now_ns(CLOCK_THREAD_CPUTIME_ID);
      VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO,
         .commandBufferCount = 1, .pCommandBuffers = &cb };
      CK(vkQueueSubmit(q, 1, &si, fence));
      uint64_t t2 = now_ns(CLOCK_MONOTONIC);
      uint64_t cpu2 = now_ns(CLOCK_THREAD_CPUTIME_ID);
      CK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 10000000000ull));
      uint64_t t3 = now_ns(CLOCK_MONOTONIC);
      uint64_t cpu3 = now_ns(CLOCK_THREAD_CPUTIME_ID);
      CK(vkResetFences(dev, 1, &fence));
      if (push) {
         expect("push", &g.rb, 0, W / 2, H / 2, (draws - 1) & 1 ? 255 : 0,
                (draws - 1) & 1 ? 0 : 255, 0, 255);
      } else if (draws > 1) {
         expect("static-left", &g.rb, 0, W / 4, H / 2, 255, 0, 0, 255);
         expect("static-right", &g.rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
      }
      if (errors)
         break;
      if (sample >= 2) {
         printf("{\"case\":\"%s\",\"sample\":%u,\"draws\":%u,"
                "\"record_ns\":%"PRIu64",\"record_cpu_ns\":%"PRIu64","
                "\"submit_ns\":%"PRIu64",\"submit_cpu_ns\":%"PRIu64","
                "\"wait_ns\":%"PRIu64",\"wait_cpu_ns\":%"PRIu64","
                "\"total_ns\":%"PRIu64",\"pixels_correct\":true}\n",
                argv[1], sample - 2, draws, t1 - t0, cpu1 - cpu0,
                t2 - t1, cpu2 - cpu1, t3 - t2, cpu3 - cpu2, t3 - t0);
         fflush(stdout);
      }
   }
   CK(vkDeviceWaitIdle(dev));
   vkDestroyFence(dev, fence, NULL);
   vkDestroyPipeline(dev, pipe, NULL);
   freebuf(&vb);
   gfx_free(&g);
   vkDestroyCommandPool(dev, pool, NULL);
   vkDestroyDevice(dev, NULL);
   vkDestroyInstance(inst, NULL);
   return errors ? 1 : 0;
}
