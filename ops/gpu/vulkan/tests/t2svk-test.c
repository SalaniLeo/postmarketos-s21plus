/* Offscreen correctness tests for PanVK on the Mali-G78 (t2s).
 * Usage: t2svk-test [test...]   (no argument = all). Exit code = number of failed tests.
 * Every test renders or computes into memory and compares results on the CPU. */
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t vbuf_vert[] =
#include "shaders/vbuf_vert.h"
;
static const uint32_t color_frag[] =
#include "shaders/color_frag.h"
;
static const uint32_t vid_vert[] =
#include "shaders/vid_vert.h"
;
static const uint32_t inst_vert[] =
#include "shaders/inst_vert.h"
;
static const uint32_t mview_frag[] =
#include "shaders/mview_frag.h"
;
static const uint32_t full_vert[] =
#include "shaders/full_vert.h"
;
static const uint32_t tex_frag[] =
#include "shaders/tex_frag.h"
;
static const uint32_t drawid_vert[] =
#include "shaders/drawid_vert.h"
;
static const uint32_t comp_comp[] =
#include "shaders/comp_comp.h"
;
static const uint32_t nwg_comp[] =
#include "shaders/nwg_comp.h"
;
static const uint32_t scratch_comp[] =
#include "shaders/scratch_comp.h"
;

#define CK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { \
   fprintf(stderr, "FAIL %s:%d %s -> %d\n", __FILE__, __LINE__, #x, r_); exit(100); } } while (0)

#define W 64
#define H 64
#define FMT VK_FORMAT_R8G8B8A8_UNORM

static VkInstance inst;
static VkPhysicalDevice pd;
static VkDevice dev;
static VkQueue q;
static VkCommandPool pool;
static int has_multiview;
static int has_mdi;
static int has_draw_params;
static int has_indirect_count;
static uint32_t max_indirect_count;

static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want)
{
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
      if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
         return i;
   fprintf(stderr, "no memtype\n");
   exit(100);
}

static void init(void)
{
   VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2 };
   VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
   CK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t n = 1;
   vkEnumeratePhysicalDevices(inst, &n, &pd);
   if (!n) { fprintf(stderr, "no device\n"); exit(100); }
   VkPhysicalDeviceProperties p;
   vkGetPhysicalDeviceProperties(pd, &p);
   max_indirect_count = p.limits.maxDrawIndirectCount;
   printf("device: %s api %u.%u.%u\n", p.deviceName, VK_VERSION_MAJOR(p.apiVersion),
          VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion));

   VkPhysicalDeviceMultiviewFeatures mvf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES };
   VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &mvf };
   vkGetPhysicalDeviceFeatures2(pd, &f2);
   has_multiview = mvf.multiview;

   VkPhysicalDeviceShaderDrawParametersFeatures dpf = {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES };
   VkPhysicalDeviceFeatures2 f2b = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &dpf };
   vkGetPhysicalDeviceFeatures2(pd, &f2b);
   has_mdi = f2.features.multiDrawIndirect;
   has_draw_params = dpf.shaderDrawParameters;

   VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
   VkPhysicalDeviceFeatures2 f2c = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
   vkGetPhysicalDeviceFeatures2(pd, &f2c);
   has_indirect_count = f12.drawIndirectCount;
   printf("features: drawIndirectCount=%u geometryShader=%u tessellationShader=%u "
          "shaderClipDistance=%u shaderCullDistance=%u\n", has_indirect_count,
          f2.features.geometryShader, f2.features.tessellationShader,
          f2.features.shaderClipDistance, f2.features.shaderCullDistance);

   VkPhysicalDeviceShaderDrawParametersFeatures en_dp = {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES,
      .shaderDrawParameters = dpf.shaderDrawParameters };
   VkPhysicalDeviceVulkan12Features en12 = {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
      .drawIndirectCount = has_indirect_count };
   en_dp.pNext = &en12;
   VkPhysicalDeviceMultiviewFeatures en_mv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES,
                                               .pNext = &en_dp, .multiview = mvf.multiview };
   VkPhysicalDeviceFeatures en = { .drawIndirectFirstInstance = f2.features.drawIndirectFirstInstance,
                                   .multiDrawIndirect = f2.features.multiDrawIndirect,
                                   .occlusionQueryPrecise = f2.features.occlusionQueryPrecise };
   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
                                   .queueCount = 1, .pQueuePriorities = &prio };
   VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &en_mv,
                              .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                              .pEnabledFeatures = &en };
   CK(vkCreateDevice(pd, &dci, NULL, &dev));
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
   CK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
}

struct buf { VkBuffer b; VkDeviceMemory m; void *p; VkDeviceSize size; };

static struct buf mkbuf(VkDeviceSize sz, VkBufferUsageFlags u)
{
   struct buf r = { .size = sz };
   VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sz, .usage = u };
   CK(vkCreateBuffer(dev, &bi, NULL, &r.b));
   VkMemoryRequirements req;
   vkGetBufferMemoryRequirements(dev, r.b, &req);
   VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
      .memoryTypeIndex = memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
   CK(vkAllocateMemory(dev, &mi, NULL, &r.m));
   CK(vkBindBufferMemory(dev, r.b, r.m, 0));
   CK(vkMapMemory(dev, r.m, 0, VK_WHOLE_SIZE, 0, &r.p));
   return r;
}

static void freebuf(struct buf *b)
{
   vkDestroyBuffer(dev, b->b, NULL);
   vkFreeMemory(dev, b->m, NULL);
}

struct img { VkImage i; VkDeviceMemory m; VkImageView v; VkFormat f; uint32_t layers; };

static struct img mkimg(uint32_t w, uint32_t h, uint32_t layers, VkFormat f, VkImageUsageFlags u,
                        VkImageAspectFlags aspect)
{
   struct img r = { .f = f, .layers = layers };
   VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
      .format = f, .extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = layers,
      .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = u };
   CK(vkCreateImage(dev, &ii, NULL, &r.i));
   VkMemoryRequirements req;
   vkGetImageMemoryRequirements(dev, r.i, &req);
   VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                               .memoryTypeIndex = memtype(req.memoryTypeBits, 0) };
   CK(vkAllocateMemory(dev, &mi, NULL, &r.m));
   CK(vkBindImageMemory(dev, r.i, r.m, 0));
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = r.i,
      .viewType = layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .format = f,
      .subresourceRange = { aspect, 0, 1, 0, layers } };
   CK(vkCreateImageView(dev, &vi, NULL, &r.v));
   return r;
}

static void freeimg(struct img *i)
{
   vkDestroyImageView(dev, i->v, NULL);
   vkDestroyImage(dev, i->i, NULL);
   vkFreeMemory(dev, i->m, NULL);
}

static VkShaderModule mkshader(const uint32_t *code, size_t sz)
{
   VkShaderModuleCreateInfo si = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sz, .pCode = code };
   VkShaderModule m;
   CK(vkCreateShaderModule(dev, &si, NULL, &m));
   return m;
}

static VkCommandBuffer begin(void)
{
   VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
   VkCommandBuffer cb;
   CK(vkAllocateCommandBuffers(dev, &ai, &cb));
   VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   CK(vkBeginCommandBuffer(cb, &bi));
   return cb;
}

static void submit(VkCommandBuffer cb)
{
   CK(vkEndCommandBuffer(cb));
   VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   VkFence f;
   CK(vkCreateFence(dev, &fi, NULL, &f));
   VkSubmitInfo s = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
   CK(vkQueueSubmit(q, 1, &s, f));
   CK(vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull));
   vkDestroyFence(dev, f, NULL);
   vkFreeCommandBuffers(dev, pool, 1, &cb);
}

static void barrier(VkCommandBuffer cb, VkPipelineStageFlags src, VkAccessFlags sa,
                    VkPipelineStageFlags dst, VkAccessFlags da)
{
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = sa, .dstAccessMask = da };
   vkCmdPipelineBarrier(cb, src, dst, 0, 1, &mb, 0, NULL, 0, NULL);
}

/* Render pass with one colour attachment (cleared, stored, ends in TRANSFER_SRC), optional depth. */
static VkRenderPass mkrp_depth_ops(uint32_t view_mask, VkFormat depth,
                                  VkAttachmentLoadOp depth_load, VkAttachmentStoreOp depth_store)
{
   VkAttachmentDescription ad[2] = {
      { 0, FMT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL },
      { 0, depth, VK_SAMPLE_COUNT_1_BIT, depth_load, depth_store,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        depth_load == VK_ATTACHMENT_LOAD_OP_LOAD ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL },
   };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkAttachmentReference dr = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = 1, .pColorAttachments = &ar,
                               .pDepthStencilAttachment = depth ? &dr : NULL };
   VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                               VK_ACCESS_TRANSFER_READ_BIT, 0 };
   VkRenderPassMultiviewCreateInfo mv = { VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
                                          .subpassCount = 1, .pViewMasks = &view_mask };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .pNext = view_mask ? &mv : NULL,
                                  .attachmentCount = depth ? 2 : 1, .pAttachments = ad, .subpassCount = 1,
                                  .pSubpasses = &sd, .dependencyCount = 1, .pDependencies = &dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));
   return rp;
}

static VkRenderPass mkrp(uint32_t view_mask, VkFormat depth)
{
   return mkrp_depth_ops(view_mask, depth, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE);
}

static VkFramebuffer mkfb(VkRenderPass rp, VkImageView *views, uint32_t n, uint32_t layers)
{
   VkFramebufferCreateInfo fbi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
                                   .attachmentCount = n, .pAttachments = views, .width = W, .height = H,
                                   .layers = layers };
   VkFramebuffer fb;
   CK(vkCreateFramebuffer(dev, &fbi, NULL, &fb));
   return fb;
}

struct vin {
   uint32_t nb, na;
   VkVertexInputBindingDescription b[2];
   VkVertexInputAttributeDescription a[2];
};

static VkPipeline mkpipe(VkRenderPass rp, VkPipelineLayout pl, const uint32_t *vs, size_t vs_sz,
                         const uint32_t *fs, size_t fs_sz, const struct vin *vin, int depth_test)
{
   VkPipelineShaderStageCreateInfo st[2] = {
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = mkshader(vs, vs_sz), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = fs ? mkshader(fs, fs_sz) : VK_NULL_HANDLE, .pName = "main" } };
   VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
      .vertexBindingDescriptionCount = vin ? vin->nb : 0, .pVertexBindingDescriptions = vin ? vin->b : NULL,
      .vertexAttributeDescriptionCount = vin ? vin->na : 0, .pVertexAttributeDescriptions = vin ? vin->a : NULL };
   VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
   VkViewport vp = { 0, 0, W, H, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { W, H } };
   VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
   VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
      .depthTestEnable = depth_test != 0, .depthWriteEnable = depth_test != 0 && depth_test != 2,
      .depthCompareOp = depth_test == 2 ? VK_COMPARE_OP_EQUAL : depth_test == 3 ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_LESS };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = 1, .pAttachments = &cba };
   VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = fs ? 2 : 1,
      .pStages = st, .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds,
      .pColorBlendState = &cbs, .layout = pl, .renderPass = rp };
   VkPipeline p;
   CK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, NULL, &p));
   vkDestroyShaderModule(dev, st[0].module, NULL);
   vkDestroyShaderModule(dev, st[1].module, NULL);
   return p;
}

static VkPipelineLayout mkpl(VkDescriptorSetLayout *dsl, uint32_t pc_size, VkShaderStageFlags pc_stages)
{
   VkPushConstantRange pcr = { pc_stages, 0, pc_size };
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                      .setLayoutCount = dsl ? 1 : 0, .pSetLayouts = dsl,
                                      .pushConstantRangeCount = pc_size ? 1 : 0, .pPushConstantRanges = &pcr };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   return pl;
}

static void begin_rp(VkCommandBuffer cb, VkRenderPass rp, VkFramebuffer fb, float r, float g, float b)
{
   VkClearValue cv[2] = { { .color = { { r, g, b, 1.0f } } }, { .depthStencil = { 1.0f, 0 } } };
   VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
                                 .renderArea = { { 0, 0 }, { W, H } }, .clearValueCount = 2, .pClearValues = cv };
   vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
}

/* Copy all layers of a TRANSFER_SRC colour image into rb (W*H*4 bytes per layer). */
static void copy_out(VkCommandBuffer cb, struct img *im, struct buf *rb)
{
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, im->layers },
                             .imageExtent = { W, H, 1 } };
   vkCmdCopyImageToBuffer(cb, im->i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->b, 1, &bic);
   barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
           VK_ACCESS_HOST_READ_BIT);
}

static int errors;

static const uint8_t *px(struct buf *rb, uint32_t layer, uint32_t x, uint32_t y)
{
   return (const uint8_t *)rb->p + ((size_t)layer * W * H + y * W + x) * 4;
}

/* Compare one pixel with a tolerance of 2 per channel. */
static void expect(const char *t, struct buf *rb, uint32_t layer, uint32_t x, uint32_t y,
                   int r, int g, int b, int a)
{
   const uint8_t *c = px(rb, layer, x, y);
   int want[4] = { r, g, b, a };
   for (int i = 0; i < 4; i++) {
      if (want[i] >= 0 && abs(c[i] - want[i]) > 2) {
         if (errors++ < 12)
            printf("  %s: layer %u (%u,%u) = %d,%d,%d,%d want %d,%d,%d,%d\n", t, layer, x, y,
                   c[0], c[1], c[2], c[3], r, g, b, a);
         return;
      }
   }
}

/* ---- compute ---- */

static VkDescriptorSetLayout ssbo_dsl(VkShaderStageFlags st)
{
   VkDescriptorSetLayoutBinding lb = { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, st };
   VkDescriptorSetLayoutCreateInfo li = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                          .bindingCount = 1, .pBindings = &lb };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &li, NULL, &dsl));
   return dsl;
}

static VkDescriptorSet ssbo_set(VkDescriptorSetLayout dsl, VkDescriptorPool *dp, VkBuffer b)
{
   VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 };
   VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                      .poolSizeCount = 1, .pPoolSizes = &ps };
   CK(vkCreateDescriptorPool(dev, &dpi, NULL, dp));
   VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = *dp,
                                       .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds;
   CK(vkAllocateDescriptorSets(dev, &dai, &ds));
   VkDescriptorBufferInfo dbi = { b, 0, VK_WHOLE_SIZE };
   VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .descriptorCount = 1,
                              .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi };
   vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   return ds;
}

static VkPipeline mkcpipe(VkPipelineLayout pl, const uint32_t *cs, size_t sz)
{
   VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                 .module = mkshader(cs, sz), .pName = "main" }, .layout = pl };
   VkPipeline p;
   CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &p));
   vkDestroyShaderModule(dev, cpi.stage.module, NULL);
   return p;
}

static void t_compute(void)
{
   const uint32_t N = 1 << 16;
   struct buf b = mkbuf(N * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   uint32_t *p = b.p;
   for (uint32_t i = 0; i < N; i++)
      p[i] = i ^ 0x55;
   VkDescriptorSetLayout dsl = ssbo_dsl(VK_SHADER_STAGE_COMPUTE_BIT);
   VkPipelineLayout pl = mkpl(&dsl, 8, VK_SHADER_STAGE_COMPUTE_BIT);
   VkPipeline pipe = mkcpipe(pl, comp_comp, sizeof(comp_comp));
   VkDescriptorPool dp;
   VkDescriptorSet ds = ssbo_set(dsl, &dp, b.b);
   uint32_t pc[2] = { 3, 1000 };
   VkCommandBuffer cb = begin();
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
   vkCmdDispatch(cb, N / 64, 1, 1);
   barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
           VK_ACCESS_HOST_READ_BIT);
   submit(cb);
   for (uint32_t i = 0; i < N; i++) {
      uint32_t want = (i ^ 0x55) * 3 + 1000 + i;
      if (p[i] != want && errors++ < 8)
         printf("  compute [%u] = %u want %u\n", i, p[i], want);
   }
   vkDestroyPipeline(dev, pipe, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   freebuf(&b);
}

static void t_scratch_batches(void)
{
   const uint32_t batches = 32, lanes = 64;
   struct buf b = mkbuf((1 + batches) * lanes * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   VkDescriptorSetLayout dsl = ssbo_dsl(VK_SHADER_STAGE_COMPUTE_BIT);
   VkPipelineLayout pl = mkpl(&dsl, 4, VK_SHADER_STAGE_COMPUTE_BIT);
   VkPipeline pipe = mkcpipe(pl, scratch_comp, sizeof(scratch_comp));
   VkDescriptorPool dp;
   VkDescriptorSet ds = ssbo_set(dsl, &dp, b.b);
   VkCommandBuffer cb = begin();
   barrier(cb, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_WRITE_BIT,
           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   for (uint32_t batch = 0; batch < batches; batch++) {
      vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &batch);
      vkCmdDispatch(cb, 1, 1, 1);
   }
   barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
           VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
   CK(vkEndCommandBuffer(cb));
   VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   VkFence fence;
   CK(vkCreateFence(dev, &fi, NULL, &fence));
   for (uint32_t round = 0; round < 3; round++) {
      uint32_t *p = b.p;
      memset(p, 0, b.size);
      for (uint32_t t = 0; t < lanes; t++)
         p[t] = t * 31 + round * 11;
      VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
      CK(vkQueueSubmit(q, 1, &si, fence));
      CK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 10000000000ull));
      for (uint32_t batch = 0; batch < batches; batch++) {
         for (uint32_t t = 0; t < lanes; t++) {
            uint32_t seed = p[t] ^ (batch * 97), want = 0;
            for (uint32_t i = 0; i < 128; i++)
               want += ((((i * 7 + t + batch) & 127) * 17) ^ seed) ^ (i * 3);
            if (p[lanes + batch * lanes + t] != want && errors++ < 8)
               printf("  scratch_batches round %u batch %u lane %u mismatch\n", round, batch, t);
         }
      }
      CK(vkResetFences(dev, 1, &fence));
   }
   vkDestroyFence(dev, fence, NULL);
   vkFreeCommandBuffers(dev, pool, 1, &cb);
   vkDestroyPipeline(dev, pipe, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   freebuf(&b);
}

static void t_dispatch_indirect(void)
{
   const uint32_t NX = 5, NY = 3;
   struct buf b = mkbuf(4096 * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   struct buf ib = mkbuf(64, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   memset(b.p, 0, b.size);
   uint32_t *cmd = ib.p;
   cmd[0] = NX; cmd[1] = NY; cmd[2] = 1;    /* real dispatch */
   cmd[4] = 0; cmd[5] = 7; cmd[6] = 1;      /* empty dispatch: must not run */
   VkDescriptorSetLayout dsl = ssbo_dsl(VK_SHADER_STAGE_COMPUTE_BIT);
   VkPipelineLayout pl = mkpl(&dsl, 0, 0);
   VkPipeline pipe = mkcpipe(pl, nwg_comp, sizeof(nwg_comp));
   VkDescriptorPool dp;
   VkDescriptorSet ds = ssbo_set(dsl, &dp, b.b);
   VkCommandBuffer cb = begin();
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   vkCmdDispatchIndirect(cb, ib.b, 0);
   barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
   vkCmdDispatchIndirect(cb, ib.b, 16);
   barrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
           VK_ACCESS_HOST_READ_BIT);
   submit(cb);
   uint32_t *p = b.p;
   if (p[0] != NX || p[1] != NY || p[2] != 1) {
      errors++;
      printf("  dispatch_indirect: gl_NumWorkGroups = %u,%u,%u want %u,%u,1\n", p[0], p[1], p[2], NX, NY);
   }
   uint32_t n = NX * 4 * NY * 2, bad = 0;
   for (uint32_t i = 0; i < n; i++)
      if (p[4 + i] != 1)
         bad++;
   if (p[4 + n] != 0)
      bad++;
   if (bad) {
      errors++;
      printf("  dispatch_indirect: %u of %u invocation counters wrong (p[4]=%u)\n", bad, n, p[4]);
   }
   vkDestroyPipeline(dev, pipe, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   freebuf(&b);
   freebuf(&ib);
}

static void t_transfer(void)
{
   const uint32_t N = 1 << 18; /* 1 MiB */
   struct buf a = mkbuf(N * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   struct buf b = mkbuf(N * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   uint32_t *pa = a.p, *pb = b.p;
   for (uint32_t i = 0; i < N; i++) {
      pa[i] = 0x11111111;
      pb[i] = i;
   }
   uint32_t upd[16];
   for (int i = 0; i < 16; i++)
      upd[i] = 0xabc00000 + i;
   VkCommandBuffer cb = begin();
   vkCmdFillBuffer(cb, a.b, 0, VK_WHOLE_SIZE, 0xdeadbeef);         /* whole buffer */
   barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
           VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT);
   vkCmdFillBuffer(cb, a.b, 4 * 1001, 4 * 37, 0x01020304);          /* unaligned small range */
   vkCmdUpdateBuffer(cb, a.b, 4 * 2000, sizeof(upd), upd);
   VkBufferCopy bc = { .srcOffset = 4 * 100, .dstOffset = 4 * 50000, .size = 4 * 3333 };
   vkCmdCopyBuffer(cb, b.b, a.b, 1, &bc);
   barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
           VK_ACCESS_HOST_READ_BIT);
   submit(cb);
   uint32_t bad = 0;
   for (uint32_t i = 0; i < N; i++) {
      uint32_t want = 0xdeadbeef;
      if (i >= 1001 && i < 1001 + 37)
         want = 0x01020304;
      else if (i >= 2000 && i < 2016)
         want = 0xabc00000 + (i - 2000);
      else if (i >= 50000 && i < 50000 + 3333)
         want = i - 50000 + 100;
      if (pa[i] != want && bad++ < 6)
         printf("  transfer [%u] = 0x%08x want 0x%08x\n", i, pa[i], want);
   }
   if (bad) {
      errors++;
      printf("  transfer: %u words wrong\n", bad);
   }
   freebuf(&a);
   freebuf(&b);
}

static void t_clear_image(void)
{
   struct img im = mkimg(W, H, 2, FMT, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                         VK_IMAGE_ASPECT_COLOR_BIT);
   struct buf rb = mkbuf(W * H * 4 * 2, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   VkCommandBuffer cb = begin();
   VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = im.i, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 2 } };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                        NULL, 1, &ib);
   VkClearColorValue c0 = { { 1.0f, 0.0f, 0.0f, 1.0f } }, c1 = { { 0.0f, 0.0f, 1.0f, 1.0f } };
   VkImageSubresourceRange r0 = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }, r1 = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 1, 1 };
   vkCmdClearColorImage(cb, im.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c0, 1, &r0);
   vkCmdClearColorImage(cb, im.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c1, 1, &r1);
   ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
   ib.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
   ib.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
   ib.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                        1, &ib);
   copy_out(cb, &im, &rb);
   submit(cb);
   expect("clear_image", &rb, 0, 0, 0, 255, 0, 0, 255);
   expect("clear_image", &rb, 0, W - 1, H - 1, 255, 0, 0, 255);
   expect("clear_image", &rb, 1, 5, 9, 0, 0, 255, 255);
   expect("clear_image", &rb, 1, W - 1, H - 1, 0, 0, 255, 255);
   freeimg(&im);
   freebuf(&rb);
}

/* ---- graphics ---- */

struct gfx { struct img im; struct buf rb; VkRenderPass rp; VkFramebuffer fb; VkPipelineLayout pl; };

static struct gfx gfx_setup(uint32_t layers, uint32_t view_mask)
{
   struct gfx g;
   g.im = mkimg(W, H, layers, FMT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT);
   g.rb = mkbuf(W * H * 4 * layers, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   memset(g.rb.p, 0xcd, g.rb.size);
   g.rp = mkrp(view_mask, 0);
   g.fb = mkfb(g.rp, &g.im.v, 1, view_mask ? 1 : layers);
   g.pl = mkpl(NULL, 32, VK_SHADER_STAGE_VERTEX_BIT);
   return g;
}

static void gfx_free(struct gfx *g)
{
   vkDestroyFramebuffer(dev, g->fb, NULL);
   vkDestroyRenderPass(dev, g->rp, NULL);
   vkDestroyPipelineLayout(dev, g->pl, NULL);
   freeimg(&g->im);
   freebuf(&g->rb);
}

/* 6 vertices: verts 0-2 = left half triangle (red), verts 3-5 = right half triangle (green). */
static struct buf two_tris(void)
{
   float v[] = {
      -1, -1, 1, 0, 0, 1,   0, -1, 1, 0, 0, 1,   -0.5f, 1, 1, 0, 0, 1,
       0, -1, 0, 1, 0, 1,   1, -1, 0, 1, 0, 1,    0.5f, 1, 0, 1, 0, 1,
   };
   struct buf b = mkbuf(sizeof(v), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   memcpy(b.p, v, sizeof(v));
   return b;
}

static const struct vin vin_pos_col = {
   1, 2, { { 0, 24, VK_VERTEX_INPUT_RATE_VERTEX } },
   { { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 8 } },
};

/* Left half must keep the clear colour (blue), right half center must be green. */
static void check_right_only(const char *t, struct buf *rb)
{
   expect(t, rb, 0, W / 4, H / 2, 0, 0, 255, 255);
   expect(t, rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
}

enum draw_kind { DRAW_DIRECT, DRAW_INDEXED, DRAW_INDIRECT, DRAW_INDEXED_INDIRECT };

static void t_draw(enum draw_kind kind, const char *t)
{
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = two_tris();
   struct buf ib = mkbuf(256, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
   struct buf indb = mkbuf(256, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   uint16_t *idx = ib.p;
   /* indices: 4 degenerate entries (skipped by firstIndex 4), then 0,1,2 used with vertexOffset 3 -> verts 3..5 */
   idx[0] = 1; idx[1] = 1; idx[2] = 1; idx[3] = 1;
   idx[4] = 0; idx[5] = 1; idx[6] = 2;
   uint32_t *ind = indb.p;
   /* VkDrawIndirectCommand {vertexCount, instanceCount, firstVertex, firstInstance} */
   ind[0] = 3; ind[1] = 1; ind[2] = 3; ind[3] = 0;
   ind[4] = 3; ind[5] = 0; ind[6] = 0; ind[7] = 0;            /* instanceCount 0: left tri must not draw */
   /* VkDrawIndexedIndirectCommand {indexCount, instanceCount, firstIndex, vertexOffset, firstInstance} */
   ind[16] = 3; ind[17] = 1; ind[18] = 4; ind[19] = 3; ind[20] = 0;
   ind[24] = 3; ind[25] = 1; ind[26] = 4; ind[27] = 0; ind[28] = 0; /* used with indexCount patched to 0 */
   ind[24] = 0;
   VkPipeline p = mkpipe(g.rp, g.pl, vbuf_vert, sizeof(vbuf_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
   vkCmdBindIndexBuffer(cb, ib.b, 0, VK_INDEX_TYPE_UINT16);
   switch (kind) {
   case DRAW_DIRECT:
      vkCmdDraw(cb, 3, 1, 3, 0);
      break;
   case DRAW_INDEXED:
      vkCmdDrawIndexed(cb, 3, 1, 4, 3, 0);
      break;
   case DRAW_INDIRECT:
      vkCmdDrawIndirect(cb, indb.b, 0, 1, 16);
      vkCmdDrawIndirect(cb, indb.b, 16, 1, 16);
      break;
   case DRAW_INDEXED_INDIRECT:
      vkCmdDrawIndexedIndirect(cb, indb.b, 64, 1, 20);
      vkCmdDrawIndexedIndirect(cb, indb.b, 96, 1, 20);
      break;
   }
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   check_right_only(t, &g.rb);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&ib);
   freebuf(&indb);
   gfx_free(&g);
}

/* multiDrawIndirect with gl_DrawID: command 0 draws the right triangle (drawID 0),
 * command 1 the left one (drawID 1, red 128). */
static void t_multi_draw_indirect(void)
{
   if (!has_mdi || !has_draw_params) {
      printf("  multi_draw_indirect: multiDrawIndirect %d shaderDrawParameters %d, skipped\n", has_mdi,
             has_draw_params);
      return;
   }
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = two_tris();
   struct buf indb = mkbuf(256, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   uint32_t *ind = indb.p;
   ind[0] = 3; ind[1] = 1; ind[2] = 3; ind[3] = 0;
   ind[8] = 3; ind[9] = 1; ind[10] = 0; ind[11] = 0;
   VkPipeline p = mkpipe(g.rp, g.pl, drawid_vert, sizeof(drawid_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
   vkCmdDrawIndirect(cb, indb.b, 0, 2, 32);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("multi_draw_indirect", &g.rb, 0, W / 4, H / 2, 128, 255, 0, 255);
   expect("multi_draw_indirect", &g.rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&indb);
   gfx_free(&g);
}

/* The GPU copies a changing count from a staging buffer before drawing. Each
 * command buffer is re-submitted with counts 0, 2, 1, 0, 2, device limit. This
 * detects stale NULL/draw job types, count clamping, offsets, padded strides,
 * and gl_DrawID. Both triangles have valid arguments even when disabled. */
static void t_indirect_count(int indexed)
{
   const char *name = indexed ? "draw_indexed_indirect_count" : "draw_indirect_count";
   if (!has_indirect_count || !has_mdi || !has_draw_params) {
      printf("  %s: required features unavailable\n", name);
      errors++;
      return;
   }

   struct gfx g = gfx_setup(1, 0);
   struct buf vb = two_tris();
   struct buf ib = mkbuf(32, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
   uint16_t *idx = ib.p;
   memset(idx, 0, 32);
   idx[4] = 0; idx[5] = 1; idx[6] = 2;
   struct buf args = mkbuf(128, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   uint32_t *arg = args.p;
   memset(arg, 0, 128);
   for (int i = 0; i < 2; i++) {
      uint32_t *cmd = arg + 4 + i * 8; /* offset 16, stride 32 */
      cmd[0] = 3; cmd[1] = 1;
      cmd[2] = indexed ? 4 : (i == 0 ? 3 : 0);
      if (indexed)
         cmd[3] = i == 0 ? 3 : 0;
   }
   struct buf src = mkbuf(32, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
   struct buf count = mkbuf(32, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   memset(src.p, 0, 32);
   memset(count.p, 0xff, 32); /* wrong count offset must be visible */
   VkPipeline p = mkpipe(g.rp, g.pl, drawid_vert, sizeof(drawid_vert), color_frag,
                         sizeof(color_frag), &vin_pos_col, 0);
   const uint32_t counts[] = { 0, 2, 1, 0, 2, max_indirect_count };
   for (uint32_t maximum = 0; maximum <= 2; maximum++) {
      VkCommandBuffer cb = begin();
      VkBufferCopy cp = { .srcOffset = 4, .dstOffset = 12, .size = 4 };
      vkCmdCopyBuffer(cb, src.b, count.b, 1, &cp);
      barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
              VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
      begin_rp(cb, g.rp, g.fb, 0, 0, 1);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
      VkDeviceSize off = 0;
      vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
      vkCmdBindIndexBuffer(cb, ib.b, 0, VK_INDEX_TYPE_UINT16);
      if (indexed)
         vkCmdDrawIndexedIndirectCount(cb, args.b, 16, count.b, 12, maximum, 32);
      else
         vkCmdDrawIndirectCount(cb, args.b, 16, count.b, 12, maximum, 32);
      vkCmdEndRenderPass(cb);
      copy_out(cb, &g.im, &g.rb);
      CK(vkEndCommandBuffer(cb));

      VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
      VkFence f;
      CK(vkCreateFence(dev, &fi, NULL, &f));
      for (unsigned i = 0; i < sizeof(counts) / sizeof(counts[0]); i++) {
         ((uint32_t *)src.p)[1] = counts[i];
         memset(g.rb.p, 0xcd, g.rb.size);
         VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                             .pCommandBuffers = &cb };
         CK(vkQueueSubmit(q, 1, &si, f));
         CK(vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull));
         CK(vkResetFences(dev, 1, &f));
         uint32_t n = counts[i] < maximum ? counts[i] : maximum;
         printf("  %s: maximum=%u count=%u\n", name, maximum, counts[i]);
         expect(name, &g.rb, 0, W / 4, H / 2,
                n >= 2 ? 128 : 0, n >= 2 ? 255 : 0, n >= 2 ? 0 : 255, 255);
         expect(name, &g.rb, 0, 3 * W / 4, H / 2,
                0, n >= 1 ? 255 : 0, n >= 1 ? 0 : 255, 255);
      }
      vkDestroyFence(dev, f, NULL);
      vkFreeCommandBuffers(dev, pool, 1, &cb);
   }
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb); freebuf(&ib); freebuf(&args); freebuf(&src); freebuf(&count);
   gfx_free(&g);
}

static void t_draw_indirect_count(void) { t_indirect_count(0); }
static void t_draw_indexed_indirect_count(void) { t_indirect_count(1); }

static void t_draw_direct(void) { t_draw(DRAW_DIRECT, "draw_first_vertex"); }
static void t_draw_indexed(void) { t_draw(DRAW_INDEXED, "draw_indexed"); }
static void t_draw_indirect(void) { t_draw(DRAW_INDIRECT, "draw_indirect"); }
static void t_draw_indexed_indirect(void) { t_draw(DRAW_INDEXED_INDIRECT, "draw_indexed_indirect"); }

/* gl_VertexIndex must include firstVertex: green channel 255, red = index/255. */
static void t_vertex_index(void)
{
   struct gfx g = gfx_setup(1, 0);
   VkPipeline p = mkpipe(g.rp, g.pl, vid_vert, sizeof(vid_vert), color_frag, sizeof(color_frag), NULL, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   vkCmdDraw(cb, 3, 1, 3, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("vertex_index", &g.rb, 0, W / 4, H / 2, 0, 0, 255, 255);
   /* vertex indices 3,4,5 interpolate to red ~4/255 in the middle */
   expect("vertex_index", &g.rb, 0, 3 * W / 4, H / 2, -1, 255, 0, 255);
   const uint8_t *c = px(&g.rb, 0, 3 * W / 4, H / 2);
   if (c[0] < 3 || c[0] > 5) {
      errors++;
      printf("  vertex_index: red %d, want 3..5 (gl_VertexIndex includes firstVertex)\n", c[0]);
   }
   vkDestroyPipeline(dev, p, NULL);
   gfx_free(&g);
}

/* Per-instance attribute with firstInstance: 4 quadrant triangles, instances 1..4 of a 5 entry buffer. */
static void t_instanced(int indirect)
{
   struct gfx g = gfx_setup(1, 0);
   float tri[] = { -0.5f, -0.5f, 0.0f, -0.5f, -0.25f, 0.0f };
   float per_inst[5][4] = {
      { 9, 9, 0, 0 },                      /* instance 0: off screen, must be skipped by firstInstance */
      { 0.0f, 0.0f, 1.0f, 0.2f },          /* top left quadrant */
      { 1.0f, 0.0f, 0.0f, 0.4f },          /* top right */
      { 0.0f, 1.0f, 1.0f, 0.6f },          /* bottom left */
      { 1.0f, 1.0f, 0.0f, 0.8f },          /* bottom right */
   };
   struct buf vb = mkbuf(sizeof(tri), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   struct buf ivb = mkbuf(sizeof(per_inst), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   struct buf indb = mkbuf(64, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   memcpy(vb.p, tri, sizeof(tri));
   memcpy(ivb.p, per_inst, sizeof(per_inst));
   uint32_t *ind = indb.p;
   ind[0] = 3; ind[1] = 4; ind[2] = 0; ind[3] = 1;
   struct vin vin = {
      2, 2, { { 0, 8, VK_VERTEX_INPUT_RATE_VERTEX }, { 1, 16, VK_VERTEX_INPUT_RATE_INSTANCE } },
      { { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 } },
   };
   VkPipeline p = mkpipe(g.rp, g.pl, inst_vert, sizeof(inst_vert), color_frag, sizeof(color_frag), &vin, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkBuffer bufs[2] = { vb.b, ivb.b };
   VkDeviceSize offs[2] = { 0, 0 };
   vkCmdBindVertexBuffers(cb, 0, 2, bufs, offs);
   if (indirect)
      vkCmdDrawIndirect(cb, indb.b, 0, 1, 16);
   else
      vkCmdDraw(cb, 3, 4, 0, 1);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   const char *t = indirect ? "instanced_indirect" : "instanced";
   /* a point inside the base triangle is pixel (24,21); each offset of 1.0 NDC moves it 32 pixels */
   int cx[4] = { 24, 56, 24, 56 }, cy[4] = { 21, 21, 53, 53 };
   for (int i = 0; i < 4; i++) {
      int r = per_inst[i + 1][2] * 255.0f + 0.5f, b = per_inst[i + 1][3] * 255.0f + 0.5f;
      expect(t, &g.rb, 0, cx[i], cy[i], r, i + 1, b, 255);
   }
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&ivb);
   freebuf(&indb);
   gfx_free(&g);
}

static void t_instanced_direct(void) { t_instanced(0); }

/* Debug variant: firstInstance 0, entries 1..4 selected by the vertex buffer offset. */
static void t_instanced_offset(void)
{
   struct gfx g = gfx_setup(1, 0);
   float tri[] = { -0.5f, -0.5f, 0.0f, -0.5f, -0.25f, 0.0f };
   float per_inst[5][4] = {
      { 9, 9, 0, 0 }, { 0.0f, 0.0f, 1.0f, 0.2f }, { 1.0f, 0.0f, 0.0f, 0.4f },
      { 0.0f, 1.0f, 1.0f, 0.6f }, { 1.0f, 1.0f, 0.0f, 0.8f },
   };
   struct buf vb = mkbuf(sizeof(tri), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   struct buf ivb = mkbuf(sizeof(per_inst), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   memcpy(vb.p, tri, sizeof(tri));
   memcpy(ivb.p, per_inst, sizeof(per_inst));
   struct vin vin = {
      2, 2, { { 0, 8, VK_VERTEX_INPUT_RATE_VERTEX }, { 1, 16, VK_VERTEX_INPUT_RATE_INSTANCE } },
      { { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 } },
   };
   VkPipeline p = mkpipe(g.rp, g.pl, inst_vert, sizeof(inst_vert), color_frag, sizeof(color_frag), &vin, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkBuffer bufs[2] = { vb.b, ivb.b };
   VkDeviceSize offs[2] = { 0, 16 };
   vkCmdBindVertexBuffers(cb, 0, 2, bufs, offs);
   vkCmdDraw(cb, 3, 4, 0, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   int cx[4] = { 24, 56, 24, 56 }, cy[4] = { 21, 21, 53, 53 };
   for (int i = 0; i < 4; i++) {
      int r = per_inst[i + 1][2] * 255.0f + 0.5f, b = per_inst[i + 1][3] * 255.0f + 0.5f;
      expect("instanced_offset", &g.rb, 0, cx[i], cy[i], r, i, b, 255);
   }
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&ivb);
   gfx_free(&g);
}
static void t_instanced_indirect(void) { t_instanced(1); }

/* Layered framebuffer: all layers cleared, a draw without gl_Layer lands on layer 0 only. */
static void t_layered(void)
{
   struct gfx g = gfx_setup(3, 0);
   VkPipeline p = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), color_frag, sizeof(color_frag), NULL, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0.5f, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   float pc[5] = { 0, 1, 0, 1, 0.5f };
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("layered", &g.rb, 0, 10, 10, 0, 255, 0, 255);
   expect("layered", &g.rb, 1, 10, 10, 128, 0, 0, 255);
   expect("layered", &g.rb, 2, 50, 50, 128, 0, 0, 255);
   vkDestroyPipeline(dev, p, NULL);
   gfx_free(&g);
}

/* vkCmdClearAttachments on layers 1..2 of a 3-layer framebuffer: vk_meta draws a rect whose vertex shader
 * writes gl_Layer, so only those layers may change. */
static void t_clear_attachments_layered(void)
{
   struct gfx g = gfx_setup(3, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   VkClearAttachment ca = { VK_IMAGE_ASPECT_COLOR_BIT, 0, { .color = { { 1.0f, 1.0f, 0.0f, 1.0f } } } };
   VkClearRect cr = { { { 16, 16 }, { 32, 32 } }, 1, 2 };
   vkCmdClearAttachments(cb, 1, &ca, 1, &cr);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("clear_attachments_layered", &g.rb, 0, 32, 32, 0, 0, 255, 255);
   expect("clear_attachments_layered", &g.rb, 1, 32, 32, 255, 255, 0, 255);
   expect("clear_attachments_layered", &g.rb, 2, 32, 32, 255, 255, 0, 255);
   expect("clear_attachments_layered", &g.rb, 1, 4, 4, 0, 0, 255, 255);
   expect("clear_attachments_layered", &g.rb, 2, 60, 60, 0, 0, 255, 255);
   gfx_free(&g);
}

/* Many draws in one render pass: N direct then N indirect 1-pixel-wide triangles, each covering one column
 * stripe in turn; checks job-chain limits, batch splitting and ordering (last writer wins). */
static void t_many_draws(void)
{
   const uint32_t N = 20000;
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = two_tris();
   struct buf indb = mkbuf(16 * 2, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   uint32_t *ind = indb.p;
   ind[0] = 3; ind[1] = 1; ind[2] = 0; ind[3] = 0;   /* left (red) */
   ind[4] = 3; ind[5] = 1; ind[6] = 3; ind[7] = 0;   /* right (green) */
   VkPipeline p = mkpipe(g.rp, g.pl, vbuf_vert, sizeof(vbuf_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
   for (uint32_t i = 0; i < N; i++)
      vkCmdDraw(cb, 3, 1, (i & 1) ? 3 : 0, 0);
   for (uint32_t i = 0; i < N; i++)
      vkCmdDrawIndirect(cb, indb.b, (i & 1) ? 0 : 16, 1, 16);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   /* direct: last draw (i = N-1, odd) right green; indirect: last (odd) left red, last even right green */
   expect("many_draws", &g.rb, 0, W / 4, H / 2, 255, 0, 0, 255);
   expect("many_draws", &g.rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&indb);
   gfx_free(&g);
}

/* Re-submit one recorded command buffer (as apps do with per-swapchain-image command buffers): a large
 * non-indexed draw plus an indirect draw, submitted 4 times, image checked after each submission. */
static void t_resubmit(void)
{
   const uint32_t NV = 30000; /* 10000 triangles alternating left/right halves */
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = mkbuf(NV * 24, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   float *v = vb.p;
   for (uint32_t t = 0; t < NV / 3; t++) {
      float x0 = (t & 1) ? 0.0f : -1.0f, r = (t & 1) ? 0.0f : 1.0f, gg = (t & 1) ? 1.0f : 0.0f;
      float tri[3][2] = { { x0, -1 }, { x0 + 1, -1 }, { x0 + 0.5f, 1 } };
      for (int k = 0; k < 3; k++) {
         float *o = v + (t * 3 + k) * 6;
         o[0] = tri[k][0]; o[1] = tri[k][1]; o[2] = r; o[3] = gg; o[4] = 0; o[5] = 1;
      }
   }
   struct buf indb = mkbuf(16, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
   uint32_t *ind = indb.p;
   ind[0] = 3; ind[1] = 1; ind[2] = 3; ind[3] = 0;
   VkPipeline p = mkpipe(g.rp, g.pl, vbuf_vert, sizeof(vbuf_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
   VkCommandBuffer cb;
   CK(vkAllocateCommandBuffers(dev, &ai, &cb));
   VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   CK(vkBeginCommandBuffer(cb, &bi));
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
   vkCmdDraw(cb, NV - 3, 1, 0, 0);    /* ends with the left (red) triangle */
   vkCmdDrawIndirect(cb, indb.b, 0, 1, 16); /* right green from vertices 3..5 */
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   CK(vkEndCommandBuffer(cb));
   VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   VkFence f;
   CK(vkCreateFence(dev, &fi, NULL, &f));
   for (int i = 0; i < 4; i++) {
      memset(g.rb.p, 0xcd, g.rb.size);
      VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
      CK(vkQueueSubmit(q, 1, &si, f));
      CK(vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull));
      CK(vkResetFences(dev, 1, &f));
      expect("resubmit", &g.rb, 0, W / 4, H / 2, 255, 0, 0, 255);
      expect("resubmit", &g.rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
   }
   vkDestroyFence(dev, f, NULL);
   vkFreeCommandBuffers(dev, pool, 1, &cb);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freebuf(&indb);
   gfx_free(&g);
}

/* SIMULTANEOUS_USE: 3 command buffers re-submitted round-robin without waiting for the previous
 * submission (what vkmark does with its per-image command buffers), then one final check. */
static void t_simultaneous(void)
{
   const uint32_t NV = 30000;
   struct gfx g = gfx_setup(1, 0);
   struct buf vb = mkbuf(NV * 24, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   float *v = vb.p;
   for (uint32_t t = 0; t < NV / 3; t++) {
      float x0 = (t & 1) ? 0.0f : -1.0f, r = (t & 1) ? 0.0f : 1.0f, gg = (t & 1) ? 1.0f : 0.0f;
      float tri[3][2] = { { x0, -1 }, { x0 + 1, -1 }, { x0 + 0.5f, 1 } };
      for (int k = 0; k < 3; k++) {
         float *o = v + (t * 3 + k) * 6;
         o[0] = tri[k][0]; o[1] = tri[k][1]; o[2] = r; o[3] = gg; o[4] = 0; o[5] = 1;
      }
   }
   VkPipeline p = mkpipe(g.rp, g.pl, vbuf_vert, sizeof(vbuf_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 3 };
   VkCommandBuffer cbs[3];
   CK(vkAllocateCommandBuffers(dev, &ai, cbs));
   for (int c = 0; c < 3; c++) {
      VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                      .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT };
      CK(vkBeginCommandBuffer(cbs[c], &bi));
      begin_rp(cbs[c], g.rp, g.fb, 0, 0, 1);
      vkCmdBindPipeline(cbs[c], VK_PIPELINE_BIND_POINT_GRAPHICS, p);
      VkDeviceSize off = 0;
      vkCmdBindVertexBuffers(cbs[c], 0, 1, &vb.b, &off);
      vkCmdDraw(cbs[c], NV - 3, 1, 0, 0);
      vkCmdDraw(cbs[c], 3, 1, 3, 0);
      vkCmdEndRenderPass(cbs[c]);
      copy_out(cbs[c], &g.im, &g.rb);
      CK(vkEndCommandBuffer(cbs[c]));
   }
   for (int i = 0; i < 24; i++) {
      VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cbs[i % 3] };
      CK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
   }
   CK(vkQueueWaitIdle(q));
   expect("simultaneous", &g.rb, 0, W / 4, H / 2, 255, 0, 0, 255);
   expect("simultaneous", &g.rb, 0, 3 * W / 4, H / 2, 0, 255, 0, 255);
   vkFreeCommandBuffers(dev, pool, 3, cbs);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   gfx_free(&g);
}

/* Multiview (viewMask 0b111): each view gets its own colour from gl_ViewIndex. */
static void t_multiview(void)
{
   if (!has_multiview) {
      printf("  multiview: not supported, skipped\n");
      return;
   }
   struct gfx g = gfx_setup(3, 0x7);
   VkPipeline p = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), mview_frag, sizeof(mview_frag), NULL, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   float pc[5] = { 0, 0, 0, 0, 0.5f };
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   for (uint32_t l = 0; l < 3; l++)
      expect("multiview", &g.rb, l, 32, 32, (int)((l + 1) * 0.25f * 255.0f + 0.5f), 128, 0, 255);
   vkDestroyPipeline(dev, p, NULL);
   gfx_free(&g);
}

/* Depth test: far green full screen, then near red, then farther blue (must be rejected). */
static void t_depth(void)
{
   struct gfx g;
   g.im = mkimg(W, H, 1, FMT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT);
   struct img d = mkimg(W, H, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT);
   g.rb = mkbuf(W * H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   g.rp = mkrp(0, VK_FORMAT_D32_SFLOAT);
   VkImageView views[2] = { g.im.v, d.v };
   g.fb = mkfb(g.rp, views, 2, 1);
   g.pl = mkpl(NULL, 32, VK_SHADER_STAGE_VERTEX_BIT);
   VkPipeline p = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), color_frag, sizeof(color_frag), NULL, 1);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   float a[5] = { 0, 1, 0, 1, 0.8f }, b[5] = { 1, 0, 0, 1, 0.3f }, c[5] = { 0, 0, 1, 1, 0.6f };
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, a);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, b);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, c);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("depth", &g.rb, 0, 32, 32, 255, 0, 0, 255);
   expect("depth", &g.rb, 0, 2, 60, 255, 0, 0, 255);
   vkDestroyPipeline(dev, p, NULL);
   freeimg(&d);
   gfx_free(&g);
}

/* A separate depth prepass, then EQUAL shading with a loaded depth attachment. */
static void t_depth_reload_equal(void)
{
   struct gfx g;
   g.im = mkimg(W, H, 1, FMT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT);
   struct img d = mkimg(W, H, 1, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                        VK_IMAGE_ASPECT_DEPTH_BIT);
   g.rb = mkbuf(W * H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   g.rp = mkrp_depth_ops(0, VK_FORMAT_D32_SFLOAT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
   VkRenderPass load = mkrp_depth_ops(0, VK_FORMAT_D32_SFLOAT, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE);
   VkImageView views[2] = {g.im.v, d.v};
   g.fb = mkfb(g.rp, views, 2, 1);
   g.pl = mkpl(NULL, 32, VK_SHADER_STAGE_VERTEX_BIT);
   VkPipeline equal = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), color_frag, sizeof(color_frag), NULL, 2);
   for (unsigned mode = 0; mode < 4; mode++) {
      unsigned reverse = mode & 1;
      unsigned no_fs = mode & 2;
      VkPipeline write = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), no_fs ? NULL : color_frag,
                                no_fs ? 0 : sizeof(color_frag), NULL, reverse ? 3 : 1);
      VkCommandBuffer cb = begin();
      VkClearValue clears[2] = {{.color = {{0, 0, 0, 1}}}, {.depthStencil = {reverse ? 0.0f : 1.0f, 0}}};
      VkRenderPassBeginInfo ri = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g.rp,
         .framebuffer = g.fb, .renderArea = {{0, 0}, {W, H}}, .clearValueCount = 2, .pClearValues = clears};
      vkCmdBeginRenderPass(cb, &ri, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, write);
      float pc[5] = {0, 0, 1, 1, reverse ? 0.7f : 0.3f};
      vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
      vkCmdDraw(cb, 3, 1, 0, 0);
      vkCmdEndRenderPass(cb);
      VkPipelineStageFlags zs = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
      barrier(cb, zs, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, zs, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
      ri.renderPass = load;
      vkCmdBeginRenderPass(cb, &ri, VK_SUBPASS_CONTENTS_INLINE);
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, equal);
      pc[1] = 1; pc[2] = 0;
      vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
      vkCmdDraw(cb, 3, 1, 0, 0);
      vkCmdEndRenderPass(cb);
      copy_out(cb, &g.im, &g.rb);
      submit(cb);
      const char *label = no_fs ? (reverse ? "depth_reload_equal_nofs_reverse" : "depth_reload_equal_nofs")
                                : (reverse ? "depth_reload_equal_reverse" : "depth_reload_equal");
      expect(label, &g.rb, 0, 32, 32, 0, 255, 0, 255);
      vkDestroyPipeline(dev, write, NULL);
   }
   vkDestroyPipeline(dev, equal, NULL);
   vkDestroyRenderPass(dev, load, NULL);
   freeimg(&d);
   gfx_free(&g);
}

/* Occlusion query: draw covering the target -> samples > 0; empty query -> 0. Also CmdCopyQueryPoolResults. */
static void t_occlusion(void)
{
   struct gfx g = gfx_setup(1, 0);
   VkPipeline p = mkpipe(g.rp, g.pl, full_vert, sizeof(full_vert), color_frag, sizeof(color_frag), NULL, 0);
   VkQueryPoolCreateInfo qpi = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_OCCLUSION,
                                 .queryCount = 2 };
   VkQueryPool qp;
   CK(vkCreateQueryPool(dev, &qpi, NULL, &qp));
   struct buf qb = mkbuf(64, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   memset(qb.p, 0xee, 64);
   VkCommandBuffer cb = begin();
   vkCmdResetQueryPool(cb, qp, 0, 2);
   begin_rp(cb, g.rp, g.fb, 0, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   float pc[5] = { 1, 1, 1, 1, 0.5f };
   vkCmdPushConstants(cb, g.pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
   vkCmdBeginQuery(cb, qp, 0, VK_QUERY_CONTROL_PRECISE_BIT);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndQuery(cb, qp, 0);
   vkCmdBeginQuery(cb, qp, 1, VK_QUERY_CONTROL_PRECISE_BIT);
   vkCmdEndQuery(cb, qp, 1);
   vkCmdEndRenderPass(cb);
   vkCmdCopyQueryPoolResults(cb, qp, 0, 2, qb.b, 0, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
   barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
           VK_ACCESS_HOST_READ_BIT);
   submit(cb);
   uint64_t res[2] = { 7, 7 };
   VkResult r = vkGetQueryPoolResults(dev, qp, 0, 2, sizeof(res), res, 8,
                                      VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
   uint64_t *copied = qb.p;
   if (r != VK_SUCCESS || res[0] != W * H || res[1] != 0) {
      errors++;
      printf("  occlusion: get results r=%d %llu %llu (want %d 0)\n", r, (unsigned long long)res[0],
             (unsigned long long)res[1], W * H);
   }
   if (copied[0] != W * H || copied[1] != 0) {
      errors++;
      printf("  occlusion: copied results %llu %llu (want %d 0)\n", (unsigned long long)copied[0],
             (unsigned long long)copied[1], W * H);
   }
   vkDestroyQueryPool(dev, qp, NULL);
   freebuf(&qb);
   vkDestroyPipeline(dev, p, NULL);
   gfx_free(&g);
}

/* Texture sampling: 2x2 texture uploaded by copy, texelFetch per 32x32 block. */
static void t_texture(void)
{
   struct gfx g = gfx_setup(1, 0);
   struct img t = mkimg(2, 2, 1, FMT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                        VK_IMAGE_ASPECT_COLOR_BIT);
   struct buf up = mkbuf(16, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
   uint8_t texels[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
   memcpy(up.p, texels, 16);
   VkSamplerCreateInfo sci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
   VkSampler s;
   CK(vkCreateSampler(dev, &sci, NULL, &s));
   VkDescriptorSetLayoutBinding lb = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT };
   VkDescriptorSetLayoutCreateInfo li = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                          .bindingCount = 1, .pBindings = &lb };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &li, NULL, &dsl));
   VkPipelineLayout pl = mkpl(&dsl, 32, VK_SHADER_STAGE_VERTEX_BIT);
   VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 };
   VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                      .poolSizeCount = 1, .pPoolSizes = &ps };
   VkDescriptorPool dp;
   CK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                       .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds;
   CK(vkAllocateDescriptorSets(dev, &dai, &ds));
   VkDescriptorImageInfo dii = { s, t.v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
   VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .descriptorCount = 1,
                              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii };
   vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   VkPipeline p = mkpipe(g.rp, pl, full_vert, sizeof(full_vert), tex_frag, sizeof(tex_frag), NULL, 0);
   VkCommandBuffer cb = begin();
   VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = t.i, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                        NULL, 1, &ib);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 2, 2, 1 } };
   vkCmdCopyBufferToImage(cb, up.b, t.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
   ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
   ib.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
   ib.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
   ib.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL,
                        0, NULL, 1, &ib);
   begin_rp(cb, g.rp, g.fb, 0, 0, 0);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
   float pc[5] = { 0, 0, 0, 0, 0.5f };
   vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_VERTEX_BIT, 0, 20, pc);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   copy_out(cb, &g.im, &g.rb);
   submit(cb);
   expect("texture", &g.rb, 0, 10, 10, 255, 0, 0, 255);
   expect("texture", &g.rb, 0, 50, 10, 0, 255, 0, 255);
   expect("texture", &g.rb, 0, 10, 50, 0, 0, 255, 255);
   expect("texture", &g.rb, 0, 50, 50, 255, 255, 255, 255);
   vkDestroyPipeline(dev, p, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   vkDestroySampler(dev, s, NULL);
   freeimg(&t);
   freebuf(&up);
   gfx_free(&g);
}

/* Blit: render a 2-colour image, blit it scaled into a second image, read back. */
static void t_blit(void)
{
   struct gfx g = gfx_setup(1, 0);
   struct img dst = mkimg(W, H, 1, FMT, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                          VK_IMAGE_ASPECT_COLOR_BIT);
   struct buf vb = two_tris();
   VkPipeline p = mkpipe(g.rp, g.pl, vbuf_vert, sizeof(vbuf_vert), color_frag, sizeof(color_frag),
                         &vin_pos_col, 0);
   VkCommandBuffer cb = begin();
   begin_rp(cb, g.rp, g.fb, 0, 0, 1);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vb.b, &off);
   vkCmdDraw(cb, 6, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = dst.i, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                        NULL, 1, &ib);
   VkClearColorValue grey = { { 0.5f, 0.5f, 0.5f, 1.0f } };
   VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
   vkCmdClearColorImage(cb, dst.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &grey, 1, &rr);
   barrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
           VK_ACCESS_TRANSFER_WRITE_BIT);
   /* blit the source's top half (y 0..32) into the destination's top-left quadrant */
   VkImageBlit bl = { { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { { 0, 0, 0 }, { W, H / 2, 1 } },
                      { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { { 0, 0, 0 }, { W / 2, H / 2, 1 } } };
   vkCmdBlitImage(cb, g.im.i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  1, &bl, VK_FILTER_NEAREST);
   ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
   ib.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
   ib.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
   ib.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                        1, &ib);
   struct img tmp = dst;
   copy_out(cb, &tmp, &g.rb);
   submit(cb);
   /* source top half: left tri red near x 16, right tri green near x 48 at y near 30 (bottom of the half) */
   expect("blit", &g.rb, 0, 8, 30, 255, 0, 0, 255);
   expect("blit", &g.rb, 0, 24, 30, 0, 255, 0, 255);
   expect("blit", &g.rb, 0, 48, 48, 128, 128, 128, 255);
   vkDestroyPipeline(dev, p, NULL);
   freebuf(&vb);
   freeimg(&dst);
   gfx_free(&g);
}

static const struct { const char *name; void (*fn)(void); } tests[] = {
   { "compute", t_compute },
   { "scratch_batches", t_scratch_batches },
   { "dispatch_indirect", t_dispatch_indirect },
   { "transfer", t_transfer },
   { "clear_image", t_clear_image },
   { "draw_first_vertex", t_draw_direct },
   { "vertex_index", t_vertex_index },
   { "draw_indexed", t_draw_indexed },
   { "instanced", t_instanced_direct },
   { "instanced_offset", t_instanced_offset },
   { "draw_indirect", t_draw_indirect },
   { "draw_indexed_indirect", t_draw_indexed_indirect },
   { "instanced_indirect", t_instanced_indirect },
   { "multi_draw_indirect", t_multi_draw_indirect },
   { "draw_indirect_count", t_draw_indirect_count },
   { "draw_indexed_indirect_count", t_draw_indexed_indirect_count },
   { "layered", t_layered },
   { "multiview", t_multiview },
   { "clear_attachments_layered", t_clear_attachments_layered },
   { "many_draws", t_many_draws },
   { "resubmit", t_resubmit },
   { "simultaneous", t_simultaneous },
   { "depth", t_depth },
   { "depth_reload_equal", t_depth_reload_equal },
   { "occlusion", t_occlusion },
   { "texture", t_texture },
   { "blit", t_blit },
};

int main(int argc, char **argv)
{
   init();
   int failed = 0, ran = 0;
   for (unsigned i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
      int want = argc < 2;
      for (int a = 1; a < argc; a++)
         if (!strcmp(argv[a], tests[i].name))
            want = 1;
      if (!want)
         continue;
      errors = 0;
      tests[i].fn();
      CK(vkDeviceWaitIdle(dev));
      printf("%-24s %s\n", tests[i].name, errors ? "FAIL" : "PASS");
      fflush(stdout);
      failed += errors != 0;
      ran++;
   }
   printf("%d/%d passed\n", ran - failed, ran);
   vkDestroyCommandPool(dev, pool, NULL);
   vkDestroyDevice(dev, NULL);
   vkDestroyInstance(inst, NULL);
   return failed;
}
