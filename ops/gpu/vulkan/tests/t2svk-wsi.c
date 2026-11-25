/* Wayland WSI test for PanVK on the Mali-G78 (t2s).
 * Creates an xdg_toplevel, then for each swapchain size in the list: creates a FIFO swapchain, renders
 * FRAMES frames (clear colour changes per frame plus a 16x16 marker square written by vkCmdClearAttachments),
 * copies every swapchain image back before presenting it and checks two pixels, then destroys the swapchain.
 * Prints per-size frame counts, readback errors and the average present interval.
 * Usage: t2svk-wsi [frames]   (needs WAYLAND_DISPLAY and XDG_RUNTIME_DIR). Exit code = number of errors. */
#define VK_USE_PLATFORM_WAYLAND_KHR
#include <vulkan/vulkan.h>
#include <wayland-client.h>
#include "xdg-shell-client-protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { \
   fprintf(stderr, "FAIL %s:%d %s -> %d\n", __FILE__, __LINE__, #x, r_); exit(100); } } while (0)

static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct xdg_wm_base *wm;
static int configured;

static void wm_ping(void *d, struct xdg_wm_base *w, uint32_t serial) { xdg_wm_base_pong(w, serial); }
static const struct xdg_wm_base_listener wm_listener = { wm_ping };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
   if (!strcmp(iface, wl_compositor_interface.name))
      comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
   else if (!strcmp(iface, xdg_wm_base_interface.name)) {
      wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
      xdg_wm_base_add_listener(wm, &wm_listener, NULL);
   }
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

static void surf_configure(void *d, struct xdg_surface *s, uint32_t serial)
{
   xdg_surface_ack_configure(s, serial);
   configured = 1;
}
static const struct xdg_surface_listener surf_listener = { surf_configure };
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st) {}
static void top_close(void *d, struct xdg_toplevel *t) {}
static const struct xdg_toplevel_listener top_listener = { top_configure, top_close };

static double now(void)
{
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
   int frames = argc > 1 ? atoi(argv[1]) : 120;
   dpy = wl_display_connect(NULL);
   if (!dpy) { fprintf(stderr, "no wayland display\n"); return 100; }
   struct wl_registry *reg = wl_display_get_registry(dpy);
   wl_registry_add_listener(reg, &reg_listener, NULL);
   wl_display_roundtrip(dpy);
   if (!comp || !wm) { fprintf(stderr, "missing compositor globals\n"); return 100; }
   struct wl_surface *ws = wl_compositor_create_surface(comp);
   struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, ws);
   xdg_surface_add_listener(xs, &surf_listener, NULL);
   struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
   xdg_toplevel_add_listener(top, &top_listener, NULL);
   xdg_toplevel_set_title(top, "t2svk-wsi");
   wl_surface_commit(ws);
   while (!configured)
      wl_display_dispatch(dpy);

   const char *exts[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME };
   VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1 };
   VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai,
                                .enabledExtensionCount = 2, .ppEnabledExtensionNames = exts };
   VkInstance inst;
   CK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t n = 1;
   VkPhysicalDevice pd;
   vkEnumeratePhysicalDevices(inst, &n, &pd);
   if (!n) { fprintf(stderr, "no device\n"); return 100; }
   VkWaylandSurfaceCreateInfoKHR wsci = { VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
                                          .display = dpy, .surface = ws };
   VkSurfaceKHR surf;
   CK(vkCreateWaylandSurfaceKHR(inst, &wsci, NULL, &surf));
   VkBool32 sup = 0;
   CK(vkGetPhysicalDeviceSurfaceSupportKHR(pd, 0, surf, &sup));
   if (!sup) { fprintf(stderr, "queue family 0 cannot present\n"); return 100; }

   const char *dexts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1,
                                   .pQueuePriorities = &prio };
   VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                              .pQueueCreateInfos = &qci, .enabledExtensionCount = 1,
                              .ppEnabledExtensionNames = dexts };
   VkDevice dev;
   CK(vkCreateDevice(pd, &dci, NULL, &dev));
   VkQueue q;
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
   VkCommandPool pool;
   CK(vkCreateCommandPool(dev, &cpi, NULL, &pool));

   VkSurfaceCapabilitiesKHR caps;
   CK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(pd, surf, &caps));
   uint32_t nf = 0;
   vkGetPhysicalDeviceSurfaceFormatsKHR(pd, surf, &nf, NULL);
   VkSurfaceFormatKHR fmts[64];
   nf = nf > 64 ? 64 : nf;
   vkGetPhysicalDeviceSurfaceFormatsKHR(pd, surf, &nf, fmts);
   VkFormat fmt = VK_FORMAT_UNDEFINED;
   for (uint32_t i = 0; i < nf; i++)
      if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM && fmts[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
         fmt = fmts[i].format;
   if (fmt == VK_FORMAT_UNDEFINED) { fprintf(stderr, "no B8G8R8A8_UNORM surface format\n"); return 100; }
   int can_copy = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
   printf("surface: minImages %u usage 0x%x transfer_src %d\n", caps.minImageCount,
          caps.supportedUsageFlags, can_copy);

   VkAttachmentDescription ad = { 0, fmt, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR,
      VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
      VK_IMAGE_LAYOUT_UNDEFINED, can_copy ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = 1, .pColorAttachments = &ar };
   VkSubpassDependency dep[2] = {
      { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 },
      { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 },
   };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1,
                                  .pAttachments = &ad, .subpassCount = 1, .pSubpasses = &sd,
                                  .dependencyCount = 2, .pDependencies = dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));

   const VkExtent2D sizes[] = { { 360, 640 }, { 1080, 1200 }, { 720, 400 }, { 1080, 2400 } };
   int errors = 0;
   VkSwapchainKHR old = VK_NULL_HANDLE;
   for (unsigned si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
      VkExtent2D ext = sizes[si];
      VkSwapchainCreateInfoKHR sci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = surf,
         .minImageCount = caps.minImageCount < 3 ? 3 : caps.minImageCount, .imageFormat = fmt,
         .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, .imageExtent = ext, .imageArrayLayers = 1,
         .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (can_copy ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0),
         .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
         .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, .presentMode = VK_PRESENT_MODE_FIFO_KHR,
         .clipped = VK_TRUE, .oldSwapchain = old };
      VkSwapchainKHR sc;
      CK(vkCreateSwapchainKHR(dev, &sci, NULL, &sc));
      if (old)
         vkDestroySwapchainKHR(dev, old, NULL);
      old = sc;
      uint32_t ni = 0;
      vkGetSwapchainImagesKHR(dev, sc, &ni, NULL);
      VkImage imgs[8];
      ni = ni > 8 ? 8 : ni;
      vkGetSwapchainImagesKHR(dev, sc, &ni, imgs);
      VkImageView views[8];
      VkFramebuffer fbs[8];
      for (uint32_t i = 0; i < ni; i++) {
         VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = imgs[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
         CK(vkCreateImageView(dev, &vi, NULL, &views[i]));
         VkFramebufferCreateInfo fbi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
            .attachmentCount = 1, .pAttachments = &views[i], .width = ext.width, .height = ext.height,
            .layers = 1 };
         CK(vkCreateFramebuffer(dev, &fbi, NULL, &fbs[i]));
      }
      /* readback buffer: two pixels per frame (clear area and marker) */
      VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 256,
                                .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
      VkBuffer rb;
      CK(vkCreateBuffer(dev, &bi, NULL, &rb));
      VkMemoryRequirements req;
      vkGetBufferMemoryRequirements(dev, rb, &req);
      VkPhysicalDeviceMemoryProperties mp;
      vkGetPhysicalDeviceMemoryProperties(pd, &mp);
      uint32_t mt = 0;
      for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
         if ((req.memoryTypeBits & (1u << i)) &&
             (mp.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            mt = i;
            break;
         }
      VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                                   .memoryTypeIndex = mt };
      VkDeviceMemory rm;
      CK(vkAllocateMemory(dev, &mai, NULL, &rm));
      CK(vkBindBufferMemory(dev, rb, rm, 0));
      uint8_t *px;
      CK(vkMapMemory(dev, rm, 0, VK_WHOLE_SIZE, 0, (void **)&px));

      VkSemaphoreCreateInfo semi = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
      VkSemaphore acq, done;
      CK(vkCreateSemaphore(dev, &semi, NULL, &acq));
      CK(vkCreateSemaphore(dev, &semi, NULL, &done));
      VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
      VkFence fence;
      CK(vkCreateFence(dev, &fci, NULL, &fence));
      VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                          .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
      VkCommandBuffer cb;
      CK(vkAllocateCommandBuffers(dev, &cai, &cb));

      int bad = 0, suboptimal = 0;
      double t0 = 0, t1 = 0;
      for (int f = 0; f < frames; f++) {
         uint32_t idx;
         VkResult r = vkAcquireNextImageKHR(dev, sc, 5000000000ull, acq, VK_NULL_HANDLE, &idx);
         if (r == VK_SUBOPTIMAL_KHR)
            suboptimal++;
         else if (r != VK_SUCCESS) {
            printf("  acquire -> %d\n", r);
            errors++;
            break;
         }
         float red = (f % 4) / 3.0f;
         CK(vkResetCommandBuffer(cb, 0));
         VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                          .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
         CK(vkBeginCommandBuffer(cb, &cbi));
         VkClearValue cv = { .color = { { red, 0.25f, 0.5f, 1.0f } } };
         VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp,
                                       .framebuffer = fbs[idx], .renderArea = { { 0, 0 }, ext },
                                       .clearValueCount = 1, .pClearValues = &cv };
         vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
         VkClearAttachment ca = { VK_IMAGE_ASPECT_COLOR_BIT, 0, { .color = { { 1.0f, 1.0f, 0.0f, 1.0f } } } };
         VkClearRect cr = { { { 8 + (f % 32) * 4, 8 }, { 16, 16 } }, 0, 1 };
         vkCmdClearAttachments(cb, 1, &ca, 1, &cr);
         vkCmdEndRenderPass(cb);
         if (can_copy) {
            VkBufferImageCopy c[2] = {
               { .bufferOffset = 0, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                 .imageOffset = { (int32_t)ext.width - 4, (int32_t)ext.height - 4, 0 }, .imageExtent = { 1, 1, 1 } },
               { .bufferOffset = 16, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                 .imageOffset = { 8 + (f % 32) * 4 + 8, 16, 0 }, .imageExtent = { 1, 1, 1 } },
            };
            vkCmdCopyImageToBuffer(cb, imgs[idx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb, 2, c);
            VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
               .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .dstAccessMask = 0,
               .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
               .image = imgs[idx], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
            VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                   .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0,
                                 NULL, 1, &ib);
         }
         CK(vkEndCommandBuffer(cb));
         VkPipelineStageFlags ws_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
         VkSubmitInfo s = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &acq,
                            .pWaitDstStageMask = &ws_stage, .commandBufferCount = 1, .pCommandBuffers = &cb,
                            .signalSemaphoreCount = 1, .pSignalSemaphores = &done };
         CK(vkQueueSubmit(q, 1, &s, fence));
         VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
                                 .pWaitSemaphores = &done, .swapchainCount = 1, .pSwapchains = &sc,
                                 .pImageIndices = &idx };
         r = vkQueuePresentKHR(q, &pi);
         if (r == VK_SUBOPTIMAL_KHR)
            suboptimal++;
         else if (r != VK_SUCCESS) {
            printf("  present -> %d\n", r);
            errors++;
            break;
         }
         CK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull));
         CK(vkResetFences(dev, 1, &fence));
         if (f == 10)
            t0 = now();
         t1 = now();
         if (can_copy) {
            /* B8G8R8A8: bytes are B,G,R,A */
            int rr = (int)(red * 255.0f + 0.5f);
            const uint8_t *c0 = px, *c1 = px + 16;
            if (abs(c0[2] - rr) > 2 || abs(c0[1] - 64) > 2 || abs(c0[0] - 128) > 2 ||
                c1[2] != 255 || c1[1] != 255 || c1[0] != 0) {
               if (bad++ < 3)
                  printf("  frame %d: corner %d,%d,%d want %d,64,128; marker %d,%d,%d want 255,255,0\n", f,
                         c0[2], c0[1], c0[0], rr, c1[2], c1[1], c1[0]);
            }
         }
      }
      CK(vkDeviceWaitIdle(dev));
      double interval = frames > 11 ? (t1 - t0) / (frames - 11) * 1000.0 : 0;
      printf("size %ux%u: %d frames, %d images, readback errors %d, suboptimal %d, avg frame %.2f ms\n",
             ext.width, ext.height, frames, ni, bad, suboptimal, interval);
      errors += bad != 0;
      vkFreeCommandBuffers(dev, pool, 1, &cb);
      vkDestroyFence(dev, fence, NULL);
      vkDestroySemaphore(dev, acq, NULL);
      vkDestroySemaphore(dev, done, NULL);
      vkDestroyBuffer(dev, rb, NULL);
      vkFreeMemory(dev, rm, NULL);
      for (uint32_t i = 0; i < ni; i++) {
         vkDestroyFramebuffer(dev, fbs[i], NULL);
         vkDestroyImageView(dev, views[i], NULL);
      }
   }
   vkDestroySwapchainKHR(dev, old, NULL);
   vkDestroyRenderPass(dev, rp, NULL);
   vkDestroyCommandPool(dev, pool, NULL);
   vkDestroyDevice(dev, NULL);
   vkDestroySurfaceKHR(inst, surf, NULL);
   vkDestroyInstance(inst, NULL);
   xdg_toplevel_destroy(top);
   xdg_surface_destroy(xs);
   wl_surface_destroy(ws);
   wl_display_disconnect(dpy);
   printf("wsi: %s\n", errors ? "FAIL" : "PASS");
   return errors;
}
