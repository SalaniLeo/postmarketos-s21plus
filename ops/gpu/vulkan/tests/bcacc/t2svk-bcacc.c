/* BC accuracy on PanVK (t2s, G78 has no BC: the driver transcodes BC -> ASTC 4x4).
 * Encodes a smooth 64x64 image (colour gradients + a grey ramp) as BC1 and BC7 mode 6, uploads it,
 * texelFetches every texel and compares with a CPU decode of the same blocks.
 * Reports mean/max absolute error (0-255) and the mean error on the grey ramp's chroma.
 * Usage: t2svk-bcacc. Exit code = number of formats whose max error exceeds 24. */
#include <vulkan/vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t cs_code[] =
#include "fetch_comp.h"
;

#define S 64
#define CK(x) do { VkResult r_ = (x); if (r_) { fprintf(stderr, "%s:%d %s = %d\n", __FILE__, __LINE__, #x, r_); exit(100); } } while (0)

static VkPhysicalDevice pd;
static VkDevice dev;
static VkQueue q;
static VkCommandPool pool;

static uint8_t img[S][S][4];

static void make_image(void)
{
   for (int y = 0; y < S; y++)
      for (int x = 0; x < S; x++) {
         float r, g, b;
         if (y < 16) { /* grey ramp */
            r = g = b = x / 63.0f;
         } else {
            r = 0.5f + 0.35f * sinf(x * 0.11f + y * 0.05f);
            g = 0.45f + 0.3f * sinf(x * 0.07f - y * 0.09f + 1.0f);
            b = 0.4f + 0.3f * cosf(y * 0.08f + 0.5f);
         }
         img[y][x][0] = lrintf(r * 255); img[y][x][1] = lrintf(g * 255); img[y][x][2] = lrintf(b * 255);
         img[y][x][3] = 255;
      }
}

/* ---- BC1 ---- */
static uint16_t to565(const int c[3]) { return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3; }
static void from565(uint16_t v, int c[3])
{
   c[0] = (v >> 11) * 255 / 31; c[1] = ((v >> 5) & 63) * 255 / 63; c[2] = (v & 31) * 255 / 31;
}

static void bc1_encode(int bx, int by, uint8_t out[8])
{
   int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 };
   for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++)
         for (int c = 0; c < 3; c++) {
            int v = img[by * 4 + y][bx * 4 + x][c];
            if (v < lo[c]) lo[c] = v;
            if (v > hi[c]) hi[c] = v;
         }
   uint16_t c0 = to565(hi), c1 = to565(lo);
   if (c0 < c1) { uint16_t t = c0; c0 = c1; c1 = t; }
   if (c0 == c1) { if (c0 < 0xffff) c0++; else c1--; }
   int p[4][3];
   from565(c0, p[0]); from565(c1, p[1]);
   for (int c = 0; c < 3; c++) {
      p[2][c] = (2 * p[0][c] + p[1][c]) / 3;
      p[3][c] = (p[0][c] + 2 * p[1][c]) / 3;
   }
   uint32_t idx = 0;
   for (int i = 0; i < 16; i++) {
      const uint8_t *t = img[by * 4 + i / 4][bx * 4 + i % 4];
      int best = 0, bd = 1 << 30;
      for (int k = 0; k < 4; k++) {
         int d = 0;
         for (int c = 0; c < 3; c++) d += (t[c] - p[k][c]) * (t[c] - p[k][c]);
         if (d < bd) { bd = d; best = k; }
      }
      idx |= (uint32_t)best << (2 * i);
   }
   out[0] = c0; out[1] = c0 >> 8; out[2] = c1; out[3] = c1 >> 8;
   memcpy(out + 4, &idx, 4);
}

static void bc1_decode(const uint8_t in[8], uint8_t out[16][4])
{
   uint16_t c0 = in[0] | in[1] << 8, c1 = in[2] | in[3] << 8;
   uint32_t idx;
   memcpy(&idx, in + 4, 4);
   int p[4][3];
   from565(c0, p[0]); from565(c1, p[1]);
   for (int c = 0; c < 3; c++) {
      p[2][c] = (2 * p[0][c] + p[1][c]) / 3;
      p[3][c] = (p[0][c] + 2 * p[1][c]) / 3;
   }
   for (int i = 0; i < 16; i++) {
      int k = (idx >> (2 * i)) & 3;
      for (int c = 0; c < 3; c++) out[i][c] = p[k][c];
      out[i][3] = 255;
   }
}

/* ---- BC7 mode 6: 7-bit RGBA endpoints + 1 p-bit each, 4-bit indices, one subset ---- */
static const int w4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };

struct bits { uint8_t *b; int pos; };
static void put(struct bits *s, uint32_t v, int n)
{
   for (int i = 0; i < n; i++, s->pos++)
      if (v >> i & 1) s->b[s->pos >> 3] |= 1 << (s->pos & 7);
}
static uint32_t get(const uint8_t *b, int *pos, int n)
{
   uint32_t v = 0;
   for (int i = 0; i < n; i++, (*pos)++)
      v |= (uint32_t)(b[*pos >> 3] >> (*pos & 7) & 1) << i;
   return v;
}

static void bc7_encode(int bx, int by, uint8_t out[16])
{
   int lo[4] = { 255, 255, 255, 255 }, hi[4] = { 0, 0, 0, 0 };
   for (int i = 0; i < 16; i++)
      for (int c = 0; c < 4; c++) {
         int v = img[by * 4 + i / 4][bx * 4 + i % 4][c];
         if (v < lo[c]) lo[c] = v;
         if (v > hi[c]) hi[c] = v;
      }
   int e[2][4];
   for (int c = 0; c < 4; c++) { e[0][c] = lo[c] >> 1; e[1][c] = hi[c] >> 1; }
   float ef[2][4];
   for (int k = 0; k < 2; k++)
      for (int c = 0; c < 4; c++) ef[k][c] = (e[k][c] << 1) | (e[k][c] >> 6); /* p-bit 0: value = e<<1 */
   for (int k = 0; k < 2; k++)
      for (int c = 0; c < 4; c++) ef[k][c] = e[k][c] << 1;
   int idx[16];
   for (int i = 0; i < 16; i++) {
      const uint8_t *t = img[by * 4 + i / 4][bx * 4 + i % 4];
      int best = 0, bd = 1 << 30;
      for (int k = 0; k < 16; k++) {
         int d = 0;
         for (int c = 0; c < 4; c++) {
            int v = ((int)ef[0][c] * (64 - w4[k]) + (int)ef[1][c] * w4[k] + 32) >> 6;
            d += (t[c] - v) * (t[c] - v);
         }
         if (d < bd) { bd = d; best = k; }
      }
      idx[i] = best;
   }
   if (idx[0] & 8) { /* anchor MSB must be 0: swap endpoints, invert indices */
      for (int c = 0; c < 4; c++) { int t = e[0][c]; e[0][c] = e[1][c]; e[1][c] = t; }
      for (int i = 0; i < 16; i++) idx[i] = 15 - idx[i];
   }
   memset(out, 0, 16);
   struct bits s = { out, 0 };
   put(&s, 1 << 6, 7);
   for (int c = 0; c < 4; c++) { put(&s, e[0][c], 7); put(&s, e[1][c], 7); }
   put(&s, 0, 1); put(&s, 0, 1);
   for (int i = 0; i < 16; i++) put(&s, idx[i], i ? 4 : 3);
}

static void bc7_decode_mode6(const uint8_t in[16], uint8_t out[16][4])
{
   int pos = 0;
   if (get(in, &pos, 7) != 1 << 6) { memset(out, 0, 64); return; }
   int e[2][4];
   for (int c = 0; c < 4; c++) { e[0][c] = get(in, &pos, 7); e[1][c] = get(in, &pos, 7); }
   int p0 = get(in, &pos, 1), p1 = get(in, &pos, 1);
   for (int c = 0; c < 4; c++) { e[0][c] = e[0][c] << 1 | p0; e[1][c] = e[1][c] << 1 | p1; }
   for (int i = 0; i < 16; i++) {
      int k = get(in, &pos, i ? 4 : 3);
      for (int c = 0; c < 4; c++) out[i][c] = (e[0][c] * (64 - w4[k]) + e[1][c] * w4[k] + 32) >> 6;
   }
}

/* ---- Vulkan ---- */
static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want)
{
   VkPhysicalDeviceMemoryProperties mp;
   vkGetPhysicalDeviceMemoryProperties(pd, &mp);
   for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
      if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
         return i;
   exit(100);
}

struct buf { VkBuffer b; VkDeviceMemory m; void *p; };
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
   return r;
}

static float srgb_to_linear(float c)
{
   return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

/* Upload blocks as format f, texelFetch all texels into res (RGBA float). */
static void gpu_fetch(VkFormat f, const void *blocks, size_t bsize, float (*res)[4])
{
   VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f,
      .extent = { S, S, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
      .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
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
   struct buf up = mkbuf(bsize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
   memcpy(up.p, blocks, bsize);
   struct buf out = mkbuf(S * S * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
   VkSamplerCreateInfo si = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
   VkSampler smp;
   CK(vkCreateSampler(dev, &si, NULL, &smp));
   VkDescriptorSetLayoutBinding b[2] = {
      { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
      { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT } };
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
      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds, .dstBinding = 1, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &dbi } };
   vkUpdateDescriptorSets(dev, 2, w, 0, NULL);
   VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 4 };
   VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                      .pSetLayouts = &dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
   VkPipelineLayout pl;
   CK(vkCreatePipelineLayout(dev, &pli, NULL, &pl));
   VkShaderModuleCreateInfo smi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(cs_code),
                                    .pCode = cs_code };
   VkShaderModule sm;
   CK(vkCreateShaderModule(dev, &smi, NULL, &sm));
   VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                 .module = sm, .pName = "main" }, .layout = pl };
   VkPipeline p;
   CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &p));
   VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
   VkCommandBuffer cb;
   CK(vkAllocateCommandBuffers(dev, &ai, &cb));
   VkCommandBufferBeginInfo bgi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   CK(vkBeginCommandBuffer(cb, &bgi));
   VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = im,
      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL,
                        1, &ib);
   VkBufferImageCopy bic = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { S, S, 1 } };
   vkCmdCopyBufferToImage(cb, up.b, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
   ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
   ib.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
   ib.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
   ib.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0,
                        NULL, 1, &ib);
   vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p);
   vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
   uint32_t wdt = S;
   vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &wdt);
   vkCmdDispatch(cb, S / 8, S / 8, 1);
   VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
   vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL,
                        0, NULL);
   CK(vkEndCommandBuffer(cb));
   VkSubmitInfo sbi = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
   CK(vkQueueSubmit(q, 1, &sbi, VK_NULL_HANDLE));
   CK(vkQueueWaitIdle(q));
   memcpy(res, out.p, S * S * 16);
}

static int run(const char *name, VkFormat f, int bc7, int srgb)
{
   size_t bs = bc7 ? 16 : 8, n = (S / 4) * (S / 4);
   uint8_t *blocks = calloc(n, bs);
   static uint8_t ref[S][S][4];
   for (int by = 0; by < S / 4; by++)
      for (int bx = 0; bx < S / 4; bx++) {
         uint8_t *blk = blocks + (by * (S / 4) + bx) * bs, dec[16][4];
         if (bc7) { bc7_encode(bx, by, blk); bc7_decode_mode6(blk, dec); }
         else { bc1_encode(bx, by, blk); bc1_decode(blk, dec); }
         for (int i = 0; i < 16; i++) memcpy(ref[by * 4 + i / 4][bx * 4 + i % 4], dec[i], 4);
      }
   static float res[S * S][4];
   gpu_fetch(f, blocks, n * bs, res);
   double sum = 0, grey_chroma = 0;
   float maxe = 0;
   int mx = 0, my = 0;
   for (int y = 0; y < S; y++)
      for (int x = 0; x < S; x++) {
         float got[3];
         for (int c = 0; c < 3; c++) {
            float want = ref[y][x][c] / 255.0f;
            if (srgb) want = srgb_to_linear(want);
            got[c] = res[y * S + x][c];
            float e = fabsf(got[c] - want) * 255.0f;
            sum += e;
            if (e > maxe) { maxe = e; mx = x; my = y; }
         }
         if (y < 16)
            grey_chroma += (fabsf(got[0] - got[1]) + fabsf(got[1] - got[2]) + fabsf(got[0] - got[2])) * 255.0f / 3;
      }
   printf("%-14s mean %5.2f  max %6.1f at (%d,%d) got %.3f,%.3f,%.3f ref %d,%d,%d  grey-ramp chroma %5.2f\n",
          name, sum / (S * S * 3), maxe, mx, my, res[my * S + mx][0], res[my * S + mx][1], res[my * S + mx][2],
          ref[my][mx][0], ref[my][mx][1], ref[my][mx][2], grey_chroma / (16 * S));
   printf("   row 8 (grey) x=0,16,32,48,63:");
   for (int x = 0; x < S; x += 16)
      printf(" [%.0f %.0f %.0f]", res[8 * S + x][0] * 255, res[8 * S + x][1] * 255, res[8 * S + x][2] * 255);
   printf("\n");
   free(blocks);
   return maxe > 24;
}

int main(void)
{
   VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1 };
   VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
   VkInstance inst;
   CK(vkCreateInstance(&ici, NULL, &inst));
   uint32_t n = 1;
   vkEnumeratePhysicalDevices(inst, &n, &pd);
   VkPhysicalDeviceFeatures pf;
   vkGetPhysicalDeviceFeatures(pd, &pf);
   if (!pf.textureCompressionBC) { printf("no textureCompressionBC\n"); return 100; }
   VkPhysicalDeviceFeatures en = { .textureCompressionBC = VK_TRUE };
   float prio = 1.0f;
   VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
                                   .queueCount = 1, .pQueuePriorities = &prio };
   VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                              .pQueueCreateInfos = &qci, .pEnabledFeatures = &en };
   CK(vkCreateDevice(pd, &dci, NULL, &dev));
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
   CK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
   make_image();
   int failed = 0;
   failed += run("bc1_unorm", VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 0, 0);
   failed += run("bc1_srgb", VK_FORMAT_BC1_RGBA_SRGB_BLOCK, 0, 1);
   failed += run("bc7_unorm_m6", VK_FORMAT_BC7_UNORM_BLOCK, 1, 0);
   failed += run("bc7_srgb_m6", VK_FORMAT_BC7_SRGB_BLOCK, 1, 1);
   return failed;
}
