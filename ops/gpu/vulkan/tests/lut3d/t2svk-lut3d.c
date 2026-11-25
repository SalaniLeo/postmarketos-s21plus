/* UE4-style colour-grading LUT test for PanVK (t2s): DRG shows false colours.
 * A: render a 32^3 3D image through a 2D_ARRAY view, one instance per slice, a geometry shader sets
 *    gl_Layer (what UE4's LUT combine pass does via DXVK); read back with vkCmdCopyImageToBuffer.
 * B: upload a known LUT with vkCmdCopyBufferToImage, sample it as sampler3D (linear) from a compute
 *    shader at texel centres and between texels.
 * C: compute imageStore into a 3D storage image (UE4.27 CombineLUTs CS), read back.
 * D: render an HDR ramp into B10G11R11_UFLOAT / R16G16B16A16_SFLOAT and texelFetch it back.
 * Formats: R8G8B8A8_UNORM and A2B10G10R10_UNORM_PACK32. Usage: t2svk-lut3d. Exit code = failures. */
#include <vulkan/vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t vs_code[] =
#include "lut_vert.h"
;
static const uint32_t gs_code[] =
#include "lut_geom.h"
;
static const uint32_t fs_code[] =
#include "lut_frag.h"
;
static const uint32_t cs_code[] =
#include "sample_comp.h"
;
static const uint32_t st_rgba8[] =
#include "store_rgba8_comp.h"
;
static const uint32_t st_rgb10a2[] =
#include "store_rgb10a2_comp.h"
;
static const uint32_t st_nofmt[] =
#include "store_nofmt_comp.h"
;
static const uint32_t fmt_vs[] =
#include "fmt_vert.h"
;
static const uint32_t fmt_fs[] =
#include "fmt_frag.h"
;
static const uint32_t fmt_cs[] =
#include "fmtsample_comp.h"
;
static const uint32_t mrt_fs[] =
#include "mrt_frag.h"
;
static const uint32_t mrtsplit_fs[] =
#include "mrtsplit_frag.h"
;
static const uint32_t mrtidx_fs[] =
#include "mrtidx_frag.h"
;
static const uint32_t mrtubo_fs[] =
#include "mrtubo_frag.h"
;
static const uint32_t mrtdemote_fs[] =
#include "mrtdemote_frag.h"
;
static const uint32_t vfmt_vs[] =
#include "vfmt_vert.h"
;
static const uint32_t vfmt_fs[] =
#include "vfmt_frag.h"
;

#define N 32
#define CK(x) do { VkResult r_ = (x); if (r_) { fprintf(stderr, "%s:%d %s = %d\n", __FILE__, __LINE__, #x, r_); exit(100); } } while (0)

static VkInstance inst;
static VkPhysicalDevice pd;
static VkDevice dev;
static VkQueue q;
static VkCommandPool pool;
static int errors;

struct buf { VkBuffer b; VkDeviceMemory m; void *p; };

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

static struct buf mkbuf(VkDeviceSize sz, VkBufferUsageFlags u)
{
   struct buf r;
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
   memset(r.p, 0xcd, sz);
   return r;
}

static VkShaderModule mksh(const uint32_t *c, size_t sz)
{
   VkShaderModuleCreateInfo si = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sz, .pCode = c };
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
   VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
   CK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
   CK(vkQueueWaitIdle(q));
   vkFreeCommandBuffers(dev, pool, 1, &cb);
}

static void img_barrier(VkCommandBuffer cb, VkImage im, VkImageLayout from, VkImageLayout to,
                        VkPipelineStageFlags ss, VkAccessFlags sa, VkPipelineStageFlags ds, VkAccessFlags da)
{
   VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = sa, .dstAccessMask = da,
      .oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = im,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   vkCmdPipelineBarrier(cb, ss, ds, 0, 0, NULL, 0, NULL, 1, &b);
}

/* Texel (r, g, b, a) in [0,1] from the packed 32-bit value of either format. */
static void decode(VkFormat f, uint32_t v, float o[4])
{
   if (f == VK_FORMAT_R8G8B8A8_UNORM) {
      for (int i = 0; i < 4; i++)
         o[i] = ((v >> (8 * i)) & 0xff) / 255.0f;
   } else { /* A2B10G10R10: R in bits 0-9, G 10-19, B 20-29, A 30-31 */
      for (int i = 0; i < 3; i++)
         o[i] = ((v >> (10 * i)) & 0x3ff) / 1023.0f;
      o[3] = (v >> 30) / 3.0f;
   }
}

static uint32_t encode(VkFormat f, const float c[4])
{
   if (f == VK_FORMAT_R8G8B8A8_UNORM) {
      uint32_t v = 0;
      for (int i = 0; i < 4; i++)
         v |= (uint32_t)lrintf(c[i] * 255.0f) << (8 * i);
      return v;
   }
   uint32_t v = 0;
   for (int i = 0; i < 3; i++)
      v |= (uint32_t)lrintf(c[i] * 1023.0f) << (10 * i);
   return v | (uint32_t)lrintf(c[3] * 3.0f) << 30;
}

static VkImage mk3d(VkFormat f, VkImageUsageFlags u, VkImageCreateFlags fl, VkDeviceMemory *mem)
{
   VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .flags = fl, .imageType = VK_IMAGE_TYPE_3D,
      .format = f, .extent = { N, N, N }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
      .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = u };
   VkImage im;
   CK(vkCreateImage(dev, &ii, NULL, &im));
   VkMemoryRequirements req;
   vkGetImageMemoryRequirements(dev, im, &req);
   VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                               .memoryTypeIndex = memtype(req.memoryTypeBits, 0) };
   CK(vkAllocateMemory(dev, &mi, NULL, mem));
   CK(vkBindImageMemory(dev, im, *mem, 0));
   return im;
}

static void check(const char *t, VkFormat f, int x, int y, int z, const float got[4], const float want[4],
                  float tol)
{
   for (int i = 0; i < 4; i++) {
      if (fabsf(got[i] - want[i]) > tol) {
         if (errors++ < 10)
            printf("  %s fmt %d texel (%d,%d,%d): got %.3f %.3f %.3f %.3f want %.3f %.3f %.3f %.3f\n", t, f,
                   x, y, z, got[0], got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
         return;
      }
   }
}

/* A: GS layered rendering into the slices of a 3D image. */
static void test_render(VkFormat f)
{
   VkDeviceMemory mem;
   VkImage im = mk3d(f, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                     VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT, &mem);
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im,
      .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format = f,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, N } };
   VkImageView v;
   CK(vkCreateImageView(dev, &vi, NULL, &v));
   VkAttachmentDescription ad = { .format = f, .samples = VK_SAMPLE_COUNT_1_BIT,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = 1, .pColorAttachments = &ar };
   VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1,
      .pAttachments = &ad, .subpassCount = 1, .pSubpasses = &sd, .dependencyCount = 1, .pDependencies = &dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));
   VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
      .attachmentCount = 1, .pAttachments = &v, .width = N, .height = N, .layers = N };
   VkFramebuffer fb;
   CK(vkCreateFramebuffer(dev, &fi, NULL, &fb));
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkPipelineShaderStageCreateInfo st[3] = {
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = mksh(vs_code, sizeof(vs_code)), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_GEOMETRY_BIT,
        .module = mksh(gs_code, sizeof(gs_code)), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = mksh(fs_code, sizeof(fs_code)), .pName = "main" } };
   VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
   VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
   VkViewport vp = { 0, 0, N, N, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { N, N } };
   VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = 1, .pAttachments = &cba };
   VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 3,
      .pStages = st, .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cbs, .layout = pl,
      .renderPass = rp };
   VkPipeline p;
   CK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, NULL, &p));
   struct buf rb = mkbuf(N * N * N * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   VkCommandBuffer cb = begin();
   VkClearValue cv = { .color = { { 1, 0, 1, 0 } } };
   VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
                                 .renderArea = { { 0, 0 }, { N, N } }, .clearValueCount = 1, .pClearValues = &cv };
   vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   vkCmdDraw(cb, 3, N, 0, 0);
   vkCmdEndRenderPass(cb);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                             .imageExtent = { N, N, N } };
   vkCmdCopyImageToBuffer(cb, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.b, 1, &bic);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
   submit(cb);
   const uint32_t *t = rb.p;
   int bad_slices = 0;
   for (int z = 0; z < N; z++) {
      int before = errors;
      for (int y = 0; y < N; y++)
         for (int x = 0; x < N; x++) {
            float got[4], want[4] = { x / 31.0f, y / 31.0f, z / 31.0f, 1.0f };
            decode(f, t[(z * N + y) * N + x], got);
            check("render", f, x, y, z, got, want, f == VK_FORMAT_R8G8B8A8_UNORM ? 1.5f / 255 : 1.5f / 1023);
         }
      bad_slices += errors != before;
   }
   if (bad_slices)
      printf("  render fmt %d: %d/%d slices wrong\n", f, bad_slices, N);
   vkDestroyPipeline(dev, p, NULL);
   for (int i = 0; i < 3; i++)
      vkDestroyShaderModule(dev, st[i].module, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyFramebuffer(dev, fb, NULL);
   vkDestroyRenderPass(dev, rp, NULL);
   vkDestroyImageView(dev, v, NULL);
   vkDestroyImage(dev, im, NULL);
   vkFreeMemory(dev, mem, NULL);
}

static void lut_value(int x, int y, int z, float c[4])
{
   c[0] = x / 31.0f; c[1] = y / 31.0f; c[2] = z / 31.0f; c[3] = 1.0f;
}

/* B: sample a known 3D LUT with linear filtering. */
static void test_sample(VkFormat f)
{
   VkDeviceMemory mem;
   VkImage im = mk3d(f, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, &mem);
   struct buf up = mkbuf(N * N * N * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
   uint32_t *u = up.p;
   for (int z = 0; z < N; z++)
      for (int y = 0; y < N; y++)
         for (int x = 0; x < N; x++) {
            float c[4];
            lut_value(x, y, z, c);
            u[(z * N + y) * N + x] = encode(f, c);
         }
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im,
      .viewType = VK_IMAGE_VIEW_TYPE_3D, .format = f, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   VkImageView v;
   CK(vkCreateImageView(dev, &vi, NULL, &v));
   VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR,
      .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxLod = 0.0f };
   VkSampler smp;
   CK(vkCreateSampler(dev, &si, NULL, &smp));
   /* coordinates: every texel centre on a sparse grid plus midpoints between texels */
   enum { NC = 1024 };
   struct buf cin = mkbuf(NC * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   struct buf cout = mkbuf(NC * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   float (*co)[4] = cin.p, want[NC][4];
   for (int i = 0; i < NC; i++) {
      int x = (i * 7) % N, y = (i * 13) % N, z = (i * 5 + i / N) % N;
      float off = (i & 1) && x < N - 1 && y < N - 1 && z < N - 1 ? 0.5f : 0.0f; /* odd: midpoint */
      co[i][0] = (x + 0.5f + off) / N; co[i][1] = (y + 0.5f + off) / N; co[i][2] = (z + 0.5f + off) / N;
      co[i][3] = 0;
      want[i][0] = (x + off) / 31.0f; want[i][1] = (y + off) / 31.0f; want[i][2] = (z + off) / 31.0f;
      want[i][3] = 1.0f;
   }
   VkDescriptorSetLayoutBinding b[3] = {
      { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
      { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
      { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT } };
   VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 3,
                                           .pBindings = b };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &dli, NULL, &dsl));
   VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 },
                                  { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2 } };
   VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                      .poolSizeCount = 2, .pPoolSizes = ps };
   VkDescriptorPool dp;
   CK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                       .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds;
   CK(vkAllocateDescriptorSets(dev, &dai, &ds));
   VkDescriptorImageInfo dii = { smp, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
   VkDescriptorBufferInfo dbi[2] = { { cin.b, 0, VK_WHOLE_SIZE }, { cout.b, 0, VK_WHOLE_SIZE } };
   VkWriteDescriptorSet w[3] = {
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii },
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 1, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[0] },
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 2, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi[1] } };
   vkUpdateDescriptorSets(dev, 3, w, 0, NULL);
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                      .pSetLayouts = &dsl };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                 .module = mksh(cs_code, sizeof(cs_code)), .pName = "main" }, .layout = pl };
   VkPipeline p;
   CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &p));
   VkCommandBuffer cb = begin();
   img_barrier(cb, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                             .imageExtent = { N, N, N } };
   vkCmdCopyBufferToImage(cb, up.b, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
   img_barrier(cb, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
               VK_ACCESS_SHADER_READ_BIT);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   vkCmdDispatch(cb, NC / 64, 1, 1);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL,
                        0, NULL);
   submit(cb);
   float (*res)[4] = cout.p;
   for (int i = 0; i < NC; i++)
      check(i & 1 ? "sample-mid" : "sample-centre", f, (int)(co[i][0] * N), (int)(co[i][1] * N),
            (int)(co[i][2] * N), res[i], want[i], 0.01f);
   vkDestroyPipeline(dev, p, NULL);
   vkDestroyShaderModule(dev, cpi.stage.module, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   vkDestroySampler(dev, smp, NULL);
   vkDestroyImageView(dev, v, NULL);
   vkDestroyImage(dev, im, NULL);
   vkFreeMemory(dev, mem, NULL);
}

/* C: compute shader imageStore into every texel of a 3D storage image. */
static int test_store(VkFormat f, const uint32_t *code, size_t sz)
{
   VkFormatProperties fp;
   vkGetPhysicalDeviceFormatProperties(pd, f, &fp);
   if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT))
      return -1;
   VkDeviceMemory mem;
   VkImage im = mk3d(f, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 0, &mem);
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im,
      .viewType = VK_IMAGE_VIEW_TYPE_3D, .format = f, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   VkImageView v;
   CK(vkCreateImageView(dev, &vi, NULL, &v));
   VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT };
   VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1,
                                           .pBindings = &b };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &dli, NULL, &dsl));
   VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 };
   VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                      .poolSizeCount = 1, .pPoolSizes = &ps };
   VkDescriptorPool dp;
   CK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                       .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds;
   CK(vkAllocateDescriptorSets(dev, &dai, &ds));
   VkDescriptorImageInfo dii = { VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL };
   VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0,
      .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &dii };
   vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                      .pSetLayouts = &dsl };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                 .module = mksh(code, sz), .pName = "main" }, .layout = pl };
   VkPipeline p;
   CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &p));
   struct buf rb = mkbuf(N * N * N * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   VkCommandBuffer cb = begin();
   img_barrier(cb, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
               VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   vkCmdDispatch(cb, N / 4, N / 4, N / 4);
   img_barrier(cb, im, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_ACCESS_TRANSFER_READ_BIT);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                             .imageExtent = { N, N, N } };
   vkCmdCopyImageToBuffer(cb, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.b, 1, &bic);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
   submit(cb);
   const uint32_t *t = rb.p;
   int bad_slices = 0;
   for (int z = 0; z < N; z++) {
      int before = errors;
      for (int y = 0; y < N; y++)
         for (int x = 0; x < N; x++) {
            float got[4], want[4] = { x / 31.0f, y / 31.0f, z / 31.0f, 1.0f };
            decode(f, t[(z * N + y) * N + x], got);
            check("store", f, x, y, z, got, want, f == VK_FORMAT_R8G8B8A8_UNORM ? 1.5f / 255 : 1.5f / 1023);
         }
      bad_slices += errors != before;
   }
   if (bad_slices)
      printf("  store fmt %d: %d/%d slices wrong\n", f, bad_slices, N);
   vkDestroyPipeline(dev, p, NULL);
   vkDestroyShaderModule(dev, cpi.stage.module, NULL);
   vkDestroyPipelineLayout(dev, pl, NULL);
   vkDestroyDescriptorPool(dev, dp, NULL);
   vkDestroyDescriptorSetLayout(dev, dsl, NULL);
   vkDestroyImageView(dev, v, NULL);
   vkDestroyImage(dev, im, NULL);
   vkFreeMemory(dev, mem, NULL);
   return 0;
}

/* D: render a ramp into a float colour format, read it back with texelFetch. */
static void test_float_rt(VkFormat f)
{
   enum { FW = 32, FH = 16 };
   VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f,
      .extent = { FW, FH, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
      .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
   VkImage im;
   CK(vkCreateImage(dev, &ii, NULL, &im));
   VkMemoryRequirements req;
   vkGetImageMemoryRequirements(dev, im, &req);
   VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                               .memoryTypeIndex = memtype(req.memoryTypeBits, 0) };
   VkDeviceMemory mem;
   CK(vkAllocateMemory(dev, &mi, NULL, &mem));
   CK(vkBindImageMemory(dev, im, mem, 0));
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im,
      .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = f, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   VkImageView v;
   CK(vkCreateImageView(dev, &vi, NULL, &v));
   VkAttachmentDescription ad = { .format = f, .samples = VK_SAMPLE_COUNT_1_BIT,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = 1, .pColorAttachments = &ar };
   VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0 };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1,
      .pAttachments = &ad, .subpassCount = 1, .pSubpasses = &sd, .dependencyCount = 1, .pDependencies = &dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));
   VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
      .attachmentCount = 1, .pAttachments = &v, .width = FW, .height = FH, .layers = 1 };
   VkFramebuffer fb;
   CK(vkCreateFramebuffer(dev, &fi, NULL, &fb));
   VkPipelineLayoutCreateInfo epli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
   VkPipelineLayout gpl;
   CK(vkCreatePipelineLayout(dev, &epli, NULL, &gpl));
   VkPipelineShaderStageCreateInfo st[2] = {
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = mksh(fmt_vs, sizeof(fmt_vs)), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = mksh(fmt_fs, sizeof(fmt_fs)), .pName = "main" } };
   VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
   VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
   VkViewport vp = { 0, 0, FW, FH, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { FW, FH } };
   VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = 1, .pAttachments = &cba };
   VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2,
      .pStages = st, .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cbs, .layout = gpl,
      .renderPass = rp };
   VkPipeline gp;
   CK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, NULL, &gp));
   VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST,
      .minFilter = VK_FILTER_NEAREST };
   VkSampler smp;
   CK(vkCreateSampler(dev, &si, NULL, &smp));
   struct buf out = mkbuf(FW * FH * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   VkDescriptorSetLayoutBinding b[2] = {
      { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
      { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT } };
   VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2,
                                           .pBindings = b };
   VkDescriptorSetLayout dsl;
   CK(vkCreateDescriptorSetLayout(dev, &dli, NULL, &dsl));
   VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1 },
                                  { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 } };
   VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                      .poolSizeCount = 2, .pPoolSizes = ps };
   VkDescriptorPool dp;
   CK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
   VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                       .descriptorSetCount = 1, .pSetLayouts = &dsl };
   VkDescriptorSet ds;
   CK(vkAllocateDescriptorSets(dev, &dai, &ds));
   VkDescriptorImageInfo dii = { smp, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
   VkDescriptorBufferInfo dbi = { out.b, 0, VK_WHOLE_SIZE };
   VkWriteDescriptorSet w[2] = {
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &dii },
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 2, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi } };
   vkUpdateDescriptorSets(dev, 2, w, 0, NULL);
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                      .pSetLayouts = &dsl };
   VkPipelineLayout cpl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &cpl));
   VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                 .module = mksh(fmt_cs, sizeof(fmt_cs)), .pName = "main" }, .layout = cpl };
   VkPipeline cp;
   CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &cp));
   VkCommandBuffer cb = begin();
   VkClearValue cv = { .color = { { 0, 0, 0, 0 } } };
   VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
                                 .renderArea = { { 0, 0 }, { FW, FH } }, .clearValueCount = 1, .pClearValues = &cv };
   vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, gp);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, cp);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, cpl, 0, 1, &ds, 0, NULL);
   vkCmdDispatch(cb, 1, FH, 1);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL,
                        0, NULL);
   submit(cb);
   float (*res)[4] = out.p;
   for (int y = 0; y < FH; y++)
      for (int x = 0; x < FW; x++) {
         float vv = x / 8.0f, want[4] = { vv, vv * 0.5f + (y & 3) * 0.25f, vv * 0.25f + (y >> 2) * 0.125f, 1.0f };
         float *got = res[y * FW + x];
         for (int c = 0; c < 4; c++) {
            if (f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 && c == 3)
               continue;
            float tol = 0.035f * (fabsf(want[c]) > 1 ? fabsf(want[c]) : 1);
            if (fabsf(got[c] - want[c]) > tol) {
               if (errors++ < 10)
                  printf("  float_rt fmt %d (%d,%d): got %.3f %.3f %.3f %.3f want %.3f %.3f %.3f %.3f\n", f, x,
                         y, got[0], got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
               break;
            }
         }
      }
   vkDestroyPipeline(dev, cp, NULL);
   vkDestroyPipeline(dev, gp, NULL);
}

static float half_to_float(uint16_t h)
{
   int e = (h >> 10) & 31, m = h & 1023;
   float v = e ? ldexpf(1.0f + m / 1024.0f, e - 15) : ldexpf(m / 1024.0f, -14);
   return h & 0x8000 ? -v : v;
}

/* E: UE4 GBuffer-like MRT: 6 colour attachments (RGBA16F, RGB10A2, 4x RGBA8) at 600x270, one draw,
 * each output a distinct constant. unused0: attachment reference 0 is VK_ATTACHMENT_UNUSED. */
static void test_mrt(int unused0, const VkFormat *mf, int NRT, int split)
{
   enum { MW = 600, MH = 270, MAXRT = 6 };
   static const float want[MAXRT][4] = { { 0.10, 0.20, 0.30, 0.40 }, { 0.50, 0.60, 0.70, 0.80 },
      { 0.90, 0.15, 0.25, 0.35 }, { 0.45, 0.55, 0.65, 0.75 }, { 0.85, 0.95, 0.05, 0.12 },
      { 0.22, 0.33, 0.44, 0.66 } };
   VkImage im[MAXRT];
   VkDeviceMemory mem[MAXRT];
   VkImageView v[MAXRT];
   VkAttachmentDescription ad[MAXRT];
   VkAttachmentReference ar[MAXRT];
   for (int i = 0; i < NRT; i++) {
      VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = mf[i],
         .extent = { MW, MH, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
         .tiling = VK_IMAGE_TILING_OPTIMAL,
         .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
      CK(vkCreateImage(dev, &ii, NULL, &im[i]));
      VkMemoryRequirements req;
      vkGetImageMemoryRequirements(dev, im[i], &req);
      VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                                  .memoryTypeIndex = memtype(req.memoryTypeBits, 0) };
      CK(vkAllocateMemory(dev, &mi, NULL, &mem[i]));
      CK(vkBindImageMemory(dev, im[i], mem[i], 0));
      VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im[i],
         .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = mf[i],
         .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
      CK(vkCreateImageView(dev, &vi, NULL, &v[i]));
      ad[i] = (VkAttachmentDescription) { .format = mf[i], .samples = VK_SAMPLE_COUNT_1_BIT,
         .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
         .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
         .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
      ar[i] = (VkAttachmentReference) { (unused0 && i == 0) ? VK_ATTACHMENT_UNUSED : (uint32_t)i,
                                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   }
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = NRT, .pColorAttachments = ar };
   VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = NRT,
      .pAttachments = ad, .subpassCount = 1, .pSubpasses = &sd, .dependencyCount = 1, .pDependencies = &dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));
   VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
      .attachmentCount = NRT, .pAttachments = v, .width = MW, .height = MH, .layers = 1 };
   VkFramebuffer fb;
   CK(vkCreateFramebuffer(dev, &fi, NULL, &fb));
   /* split == 3: outputs fed straight from a uniform buffer (UE4 material constants) */
   static const float ubo_c[8][4] = { { 0.1f, 0.2f, 0.3f, 0 }, { 0 }, { 0.7f, 0.4f, 0, 0 }, { 0.9f, 0.5f, 0.2f, 0 } };
   VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
   VkDescriptorSet ds = VK_NULL_HANDLE;
   if (split >= 3) {
      VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT };
      VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1,
                                              .pBindings = &b };
      CK(vkCreateDescriptorSetLayout(dev, &dli, NULL, &dsl));
      VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 };
      VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
                                         .poolSizeCount = 1, .pPoolSizes = &ps };
      VkDescriptorPool dp;
      CK(vkCreateDescriptorPool(dev, &dpi, NULL, &dp));
      VkDescriptorSetAllocateInfo dai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp,
                                          .descriptorSetCount = 1, .pSetLayouts = &dsl };
      CK(vkAllocateDescriptorSets(dev, &dai, &ds));
      struct buf ub = mkbuf(sizeof(ubo_c), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
      memcpy(ub.p, ubo_c, sizeof(ubo_c));
      VkDescriptorBufferInfo dbi = { ub.b, 0, VK_WHOLE_SIZE };
      VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 0,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &dbi };
      vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);
   }
   VkPipelineLayoutCreateInfo epli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                       .setLayoutCount = split >= 3, .pSetLayouts = &dsl };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &epli, NULL, &pl));
   VkPipelineShaderStageCreateInfo st[2] = {
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = mksh(fmt_vs, sizeof(fmt_vs)), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = split == 4 ? mksh(mrtdemote_fs, sizeof(mrtdemote_fs)) : split == 3 ? mksh(mrtubo_fs, sizeof(mrtubo_fs)) : split == 2 ? mksh(mrtidx_fs, sizeof(mrtidx_fs)) : split ? mksh(mrtsplit_fs, sizeof(mrtsplit_fs)) : mksh(mrt_fs, sizeof(mrt_fs)), .pName = "main" } };
   VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
   VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
   VkViewport vp = { 0, 0, MW, MH, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { MW, MH } };
   VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
   VkPipelineColorBlendAttachmentState cba[MAXRT];
   for (int i = 0; i < NRT; i++) cba[i] = (VkPipelineColorBlendAttachmentState) { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = NRT, .pAttachments = cba };
   VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2,
      .pStages = st, .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cbs, .layout = pl,
      .renderPass = rp };
   VkPipeline p;
   CK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, NULL, &p));
   struct buf rb[MAXRT];
   VkCommandBuffer cb = begin();
   VkClearValue cv[MAXRT];
   memset(cv, 0, sizeof(cv));
   VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
                                 .renderArea = { { 0, 0 }, { MW, MH } }, .clearValueCount = NRT, .pClearValues = cv };
   vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   if (split >= 3)
      vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
   vkCmdDraw(cb, 3, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   for (int i = 0; i < NRT; i++) {
      size_t bpp = mf[i] == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : mf[i] == VK_FORMAT_R32G32B32A32_SFLOAT ? 16 : 4;
      rb[i] = mkbuf(MW * MH * bpp, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
      VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                                .imageExtent = { MW, MH, 1 } };
      vkCmdCopyImageToBuffer(cb, im[i], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb[i].b, 1, &bic);
   }
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
   submit(cb);
   for (int i = 0; i < NRT; i++) {
      int px[3][2] = { { 5, 5 }, { MW / 2, MH / 2 }, { MW - 3, MH - 3 } };
      for (int k = 0; k < 3; k++) {
         size_t idx = (size_t)px[k][1] * MW + px[k][0];
         float got[4], w[4];
         memcpy(w, want[i], sizeof(w));
         if (unused0 && i == 0)
            memset(w, 0, sizeof(w)); /* unused: keeps the clear */
         if (split >= 3) {
            float fx = px[k][0] + 0.5f, fy = px[k][1] + 0.5f, nx = fx / 600.0f, ny = fy / 270.0f, nz = 0.5f;
            float l = sqrtf(nx * nx + ny * ny + nz * nz);
            const float ex[5][4] = { { 0.1f, 0.2f, 0.3f, 0 }, { nx / l * 0.5f + 0.5f, ny / l * 0.5f + 0.5f,
                                     nz / l * 0.5f + 0.5f, 0.333f }, { 0.7f, 0.4f, 0.25f, 0.631f },
                                     { 0.9f, 0.5f, 0.2f, 1.0f }, { 0, 0, 0, 0 } };
            memcpy(w, ex[i], sizeof(w));
         }
         if (mf[i] == VK_FORMAT_R16G16B16A16_SFLOAT) {
            const uint16_t *h = (const uint16_t *)rb[i].p + idx * 4;
            for (int c = 0; c < 4; c++) got[c] = half_to_float(h[c]);
         } else if (mf[i] == VK_FORMAT_R32G32B32A32_SFLOAT) {
            memcpy(got, (const float *)rb[i].p + idx * 4, 16);
         } else if (mf[i] == VK_FORMAT_B8G8R8A8_UNORM || mf[i] == VK_FORMAT_B8G8R8A8_SRGB) {
            const uint8_t *b = (const uint8_t *)rb[i].p + idx * 4;
            got[0] = b[2] / 255.0f; got[1] = b[1] / 255.0f; got[2] = b[0] / 255.0f; got[3] = b[3] / 255.0f;
            if (mf[i] == VK_FORMAT_B8G8R8A8_SRGB)
               for (int c = 0; c < 3; c++)
                  got[c] = got[c] <= 0.04045f ? got[c] / 12.92f : powf((got[c] + 0.055f) / 1.055f, 2.4f);
         } else {
            decode(mf[i], ((const uint32_t *)rb[i].p)[idx], got);
         }
         float tol = mf[i] == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ? 0.34f : 0.01f; /* 2-bit alpha */
         float ctol = mf[i] == VK_FORMAT_B8G8R8A8_SRGB ? 0.02f : 0.01f;
         for (int c = 0; c < 4; c++) {
            float t = c == 3 ? tol : ctol;
            if (fabsf(got[c] - w[c]) > t) {
               if (errors++ < 12)
                  printf("  mrt%s rt%d (%d,%d): got %.3f %.3f %.3f %.3f want %.3f %.3f %.3f %.3f\n",
                         unused0 ? "_unused0" : "", i, px[k][0], px[k][1], got[0], got[1], got[2], got[3],
                         w[0], w[1], w[2], w[3]);
               break;
            }
         }
      }
   }
   vkDestroyPipeline(dev, p, NULL);
}

static float sn8(int8_t v) { float f = v / 127.0f; return f < -1 ? -1 : f; }
static float sn16(int16_t v) { float f = v / 32767.0f; return f < -1 ? -1 : f; }
static uint16_t f2h(float f)
{
   /* exact for the test values (normal range, <= 10 mantissa bits) */
   uint32_t u;
   memcpy(&u, &f, 4);
   uint32_t sgn = (u >> 16) & 0x8000, e = (u >> 23) & 255, m = u & 0x7fffff;
   if (!e) return sgn;
   return sgn | ((e - 112) << 10) | (m >> 13);
}

/* F: vertex attribute fetch of the formats UE4 meshes use; 4 vertices drawn as points into an
 * 8x1 RGBA32F target, each point writes the fetched vec4. */
static int test_vfmt(const char *name, VkFormat f, uint32_t stride, const void *data, const float want[4][4])
{
   VkFormatProperties fp;
   vkGetPhysicalDeviceFormatProperties(pd, f, &fp);
   if (!(fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT)) {
      printf("%-29s SKIP (no vertex buffer support)\n", name);
      return 0;
   }
   enum { VW = 8 };
   VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
      .format = VK_FORMAT_R32G32B32A32_SFLOAT, .extent = { VW, 1, 1 }, .mipLevels = 1, .arrayLayers = 1,
      .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
   VkImage im;
   CK(vkCreateImage(dev, &ii, NULL, &im));
   VkMemoryRequirements req;
   vkGetImageMemoryRequirements(dev, im, &req);
   VkMemoryAllocateInfo mi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size,
                               .memoryTypeIndex = memtype(req.memoryTypeBits, 0) };
   VkDeviceMemory mem;
   CK(vkAllocateMemory(dev, &mi, NULL, &mem));
   CK(vkBindImageMemory(dev, im, mem, 0));
   VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im,
      .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R32G32B32A32_SFLOAT,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   VkImageView v;
   CK(vkCreateImageView(dev, &vi, NULL, &v));
   VkAttachmentDescription ad = { .format = VK_FORMAT_R32G32B32A32_SFLOAT, .samples = VK_SAMPLE_COUNT_1_BIT,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
   VkAttachmentReference ar = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
   VkSubpassDescription sd = { .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                               .colorAttachmentCount = 1, .pColorAttachments = &ar };
   VkSubpassDependency dep = { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0 };
   VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1,
      .pAttachments = &ad, .subpassCount = 1, .pSubpasses = &sd, .dependencyCount = 1, .pDependencies = &dep };
   VkRenderPass rp;
   CK(vkCreateRenderPass(dev, &rpi, NULL, &rp));
   VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = rp,
      .attachmentCount = 1, .pAttachments = &v, .width = VW, .height = 1, .layers = 1 };
   VkFramebuffer fb;
   CK(vkCreateFramebuffer(dev, &fi, NULL, &fb));
   VkPipelineLayoutCreateInfo epli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &epli, NULL, &pl));
   VkPipelineShaderStageCreateInfo st[2] = {
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = mksh(vfmt_vs, sizeof(vfmt_vs)), .pName = "main" },
      { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = mksh(vfmt_fs, sizeof(vfmt_fs)), .pName = "main" } };
   VkVertexInputBindingDescription vb = { 0, stride, VK_VERTEX_INPUT_RATE_VERTEX };
   VkVertexInputAttributeDescription va = { 0, 0, f, 0 };
   VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
      .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &vb,
      .vertexAttributeDescriptionCount = 1, .pVertexAttributeDescriptions = &va };
   VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST };
   VkViewport vp = { 0, 0, VW, 1, 0, 1 };
   VkRect2D sc = { { 0, 0 }, { VW, 1 } };
   VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .pViewports = &vp, .scissorCount = 1, .pScissors = &sc };
   VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
   VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
   VkPipelineColorBlendAttachmentState cba = { .colorWriteMask = 0xf };
   VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = 1, .pAttachments = &cba };
   VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2,
      .pStages = st, .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cbs, .layout = pl,
      .renderPass = rp };
   VkPipeline p;
   CK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpi, NULL, &p));
   struct buf vbuf = mkbuf(stride * 4, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
   memcpy(vbuf.p, data, stride * 4);
   struct buf rb = mkbuf(VW * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   VkCommandBuffer cb = begin();
   VkClearValue cv = { .color = { { -9, -9, -9, -9 } } };
   VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = rp, .framebuffer = fb,
                                 .renderArea = { { 0, 0 }, { VW, 1 } }, .clearValueCount = 1, .pClearValues = &cv };
   vkCmdBeginRenderPass(cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
   VkDeviceSize off = 0;
   vkCmdBindVertexBuffers(cb, 0, 1, &vbuf.b, &off);
   vkCmdDraw(cb, 4, 1, 0, 0);
   vkCmdEndRenderPass(cb);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { VW, 1, 1 } };
   vkCmdCopyImageToBuffer(cb, im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.b, 1, &bic);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
   submit(cb);
   const float (*got)[4] = rb.p;
   int bad = 0;
   for (int i = 0; i < 4; i++)
      for (int c = 0; c < 4; c++)
         if (fabsf(got[i][c] - want[i][c]) > 0.004f) {
            if (!bad++)
               printf("  %s v%d: got %.4f %.4f %.4f %.4f want %.4f %.4f %.4f %.4f\n", name, i, got[i][0], got[i][1],
                      got[i][2], got[i][3], want[i][0], want[i][1], want[i][2], want[i][3]);
            break;
         }
   printf("%-29s %s\n", name, bad ? "FAIL" : "PASS");
   vkDestroyPipeline(dev, p, NULL);
   return bad != 0;
}

static int test_vfmts(void)
{
   int failed = 0;
   float w[4][4];
   { /* R8G8B8A8_SNORM (UE4 tangents/normals) */
      int8_t d[4][4] = { { 127, -127, 64, -64 }, { 0, 1, -1, 100 }, { -128, 127, 33, -33 }, { 50, -50, 0, 127 } };
      for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) w[i][c] = sn8(d[i][c]);
      failed += test_vfmt("vtx_rgba8_snorm", VK_FORMAT_R8G8B8A8_SNORM, 4, d, w);
   }
   { /* R8G8B8A8_UNORM */
      uint8_t d[4][4] = { { 255, 0, 128, 64 }, { 1, 2, 3, 4 }, { 200, 100, 50, 25 }, { 0, 255, 0, 255 } };
      for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) w[i][c] = d[i][c] / 255.0f;
      failed += test_vfmt("vtx_rgba8_unorm", VK_FORMAT_R8G8B8A8_UNORM, 4, d, w);
      for (int i = 0; i < 4; i++) { w[i][0] = d[i][2] / 255.0f; w[i][2] = d[i][0] / 255.0f; }
      failed += test_vfmt("vtx_bgra8_unorm", VK_FORMAT_B8G8R8A8_UNORM, 4, d, w);
   }
   { /* R16G16_SFLOAT (UVs) and R16G16B16A16_SFLOAT */
      float vals[4][4] = { { 0.5f, 1.25f, -2.0f, 3.5f }, { 0.125f, -0.75f, 10.0f, 1.0f },
                           { 100.0f, 0.0f, 0.375f, -1.5f }, { 2.0f, 4.0f, 8.0f, 16.0f } };
      uint16_t d[4][4], d2[4][2];
      for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) d[i][c] = f2h(vals[i][c]);
      for (int i = 0; i < 4; i++) { d2[i][0] = d[i][0]; d2[i][1] = d[i][1]; }
      for (int i = 0; i < 4; i++) { w[i][0] = vals[i][0]; w[i][1] = vals[i][1]; w[i][2] = 0; w[i][3] = 1; }
      failed += test_vfmt("vtx_rg16f", VK_FORMAT_R16G16_SFLOAT, 4, d2, w);
      memcpy(w, vals, sizeof(w));
      failed += test_vfmt("vtx_rgba16f", VK_FORMAT_R16G16B16A16_SFLOAT, 8, d, w);
   }
   { /* R16G16B16A16_SNORM, R16G16_SNORM, R16G16_UNORM */
      int16_t d[4][4] = { { 32767, -32767, 16384, -16384 }, { 0, 1, -1, 1000 }, { -32768, 32767, 3333, -3333 },
                          { 5000, -5000, 0, 32767 } };
      for (int i = 0; i < 4; i++) for (int c = 0; c < 4; c++) w[i][c] = sn16(d[i][c]);
      failed += test_vfmt("vtx_rgba16_snorm", VK_FORMAT_R16G16B16A16_SNORM, 8, d, w);
      int16_t d2[4][2];
      for (int i = 0; i < 4; i++) { d2[i][0] = d[i][0]; d2[i][1] = d[i][1]; w[i][2] = 0; w[i][3] = 1; }
      failed += test_vfmt("vtx_rg16_snorm", VK_FORMAT_R16G16_SNORM, 4, d2, w);
      uint16_t d3[4][2] = { { 65535, 0 }, { 32768, 1 }, { 1000, 60000 }, { 12345, 54321 } };
      for (int i = 0; i < 4; i++) { w[i][0] = d3[i][0] / 65535.0f; w[i][1] = d3[i][1] / 65535.0f; }
      failed += test_vfmt("vtx_rg16_unorm", VK_FORMAT_R16G16_UNORM, 4, d3, w);
   }
   { /* A2B10G10R10_UNORM_PACK32 and R32G32B32_SFLOAT */
      uint32_t d[4];
      int v[4][4] = { { 1023, 0, 512, 3 }, { 1, 2, 3, 0 }, { 700, 300, 100, 2 }, { 0, 1023, 0, 1 } };
      for (int i = 0; i < 4; i++) {
         d[i] = v[i][0] | v[i][1] << 10 | v[i][2] << 20 | (uint32_t)v[i][3] << 30;
         for (int c = 0; c < 3; c++) w[i][c] = v[i][c] / 1023.0f;
         w[i][3] = v[i][3] / 3.0f;
      }
      failed += test_vfmt("vtx_a2b10g10r10_unorm", VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4, d, w);
      float d3[4][3] = { { 1.5f, -2.5f, 3.25f }, { 0, 0, 0 }, { 1e3f, -1e-3f, 7 }, { -1, 1, -1 } };
      for (int i = 0; i < 4; i++) { for (int c = 0; c < 3; c++) w[i][c] = d3[i][c]; w[i][3] = 1; }
      failed += test_vfmt("vtx_rgb32f", VK_FORMAT_R32G32B32_SFLOAT, 12, d3, w);
   }
   return failed;
}

int main(void)
{
   VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
   VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
   CK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t n = 1;
   vkEnumeratePhysicalDevices(inst, &n, &pd);
   if (!n) { fprintf(stderr, "no device\n"); return 100; }
   VkPhysicalDeviceFeatures pf;
   vkGetPhysicalDeviceFeatures(pd, &pf);
   if (!pf.geometryShader) { fprintf(stderr, "no geometryShader\n"); return 100; }
   VkPhysicalDeviceFeatures en = { .geometryShader = VK_TRUE,
      .shaderStorageImageWriteWithoutFormat = pf.shaderStorageImageWriteWithoutFormat };
   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
                                   .queueCount = 1, .pQueuePriorities = &prio };
   VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures demote = {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES, .shaderDemoteToHelperInvocation = 1 };
   VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &demote, .queueCreateInfoCount = 1,
                              .pQueueCreateInfos = &qci, .pEnabledFeatures = &en };
   CK(vkCreateDevice(pd, &dci, NULL, &dev));
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
   CK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
   int failed = 0;
   if (!getenv("T2S_ONLY")) {
   static const VkFormat fmts[2] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32 };
   static const char *names[2] = { "rgba8", "a2b10g10r10" };
   for (int i = 0; i < 2; i++) {
      errors = 0;
      test_render(fmts[i]);
      printf("render_gs_layer_%-12s %s\n", names[i], errors ? "FAIL" : "PASS");
      failed += !!errors;
      errors = 0;
      test_sample(fmts[i]);
      printf("sample_3d_linear_%-12s %s\n", names[i], errors ? "FAIL" : "PASS");
      failed += !!errors;
   }
   struct { const char *n; VkFormat f; const uint32_t *c; size_t sz; } st[4] = {
      { "store_3d_rgba8", VK_FORMAT_R8G8B8A8_UNORM, st_rgba8, sizeof(st_rgba8) },
      { "store_3d_rgb10a2", VK_FORMAT_A2B10G10R10_UNORM_PACK32, st_rgb10a2, sizeof(st_rgb10a2) },
      { "store_3d_nofmt_rgba8", VK_FORMAT_R8G8B8A8_UNORM, st_nofmt, sizeof(st_nofmt) },
      { "store_3d_nofmt_rgb10a2", VK_FORMAT_A2B10G10R10_UNORM_PACK32, st_nofmt, sizeof(st_nofmt) } };
   for (int i = 0; i < 4; i++) {
      errors = 0;
      int r = test_store(st[i].f, st[i].c, st[i].sz);
      printf("%-29s %s\n", st[i].n, r < 0 ? "SKIP (no storage)" : errors ? "FAIL" : "PASS");
      failed += r == 0 && errors;
   }
   static const VkFormat ff[2] = { VK_FORMAT_B10G11R11_UFLOAT_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT };
   static const char *fn[2] = { "float_rt_r11g11b10", "float_rt_rgba16f" };
   for (int i = 0; i < 2; i++) {
      errors = 0;
      test_float_rt(ff[i]);
      printf("%-29s %s\n", fn[i], errors ? "FAIL" : "PASS");
      failed += !!errors;
   }
   }
   const VkFormat F16 = VK_FORMAT_R16G16B16A16_SFLOAT, F32 = VK_FORMAT_R32G32B32A32_SFLOAT,
                  U8 = VK_FORMAT_R8G8B8A8_UNORM, R10 = VK_FORMAT_A2B10G10R10_UNORM_PACK32;
   const VkFormat B8 = VK_FORMAT_B8G8R8A8_UNORM, B8S = VK_FORMAT_B8G8R8A8_SRGB;
   const struct { const char *n; int u, nrt; VkFormat f[6]; } mt[] = {
      { "mrt6_gbuffer", 0, 6, { F16, R10, U8, U8, U8, U8 } },
      { "mrt6_unused0", 1, 6, { F16, R10, U8, U8, U8, U8 } },
      { "mrt6_rgba16f", 0, 6, { F16, F16, F16, F16, F16, F16 } },
      { "mrt6_rgba32f", 0, 6, { F32, F32, F32, F32, F32, F32 } },
      { "mrt6_mixed_f32_f16", 0, 6, { F32, F16, F32, F16, F32, F16 } },
      { "mrt5_of_6_outputs_drg", 0, 5, { F16, R10, B8, B8S, B8 } },
      { "mrt4_of_6_outputs", 0, 4, { F16, R10, B8, B8S } },
      { "mrt5_split_xyz_w_drg", 0, 5, { F16, R10, B8, B8S, B8 } },
      { "mrt6_split_xyz_w", 0, 6, { F16, R10, U8, U8, U8, U8 } },
      { "mrt5_indexed_temp_drg", 0, 5, { F16, R10, B8, B8S, B8 } },
      { "mrt6_indexed_temp", 0, 6, { F16, R10, U8, U8, U8, U8 } },
      { "mrt5_ubo_outputs_drg", 0, 5, { F16, R10, B8, B8S, B8 } },
      { "mrt5_ubo_outputs_rgba8", 0, 5, { F16, U8, U8, U8, U8 } },
      { "mrt5_demote_ubo_drg", 0, 5, { F16, R10, B8, B8S, B8 } } };
   for (unsigned m = 0; m < sizeof(mt) / sizeof(mt[0]); m++) {
      if (getenv("T2S_ONLY") && strcmp(getenv("T2S_ONLY"), mt[m].n))
         continue;
      errors = 0;
      test_mrt(mt[m].u, mt[m].f, mt[m].nrt, strstr(mt[m].n, "demote") ? 4 : strstr(mt[m].n, "ubo") ? 3 : strstr(mt[m].n, "indexed") ? 2 : strstr(mt[m].n, "split") != NULL);
      printf("%-29s %s\n", mt[m].n, errors ? "FAIL" : "PASS");
      failed += !!errors;
   }
   failed += test_vfmts();
   return failed;
}
