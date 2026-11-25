/* Regression checks for native BO reuse and batched completion fences. */
#define main correctness_main
#include "t2svk-test.c"
#undef main
#include <pthread.h>
#include <unistd.h>

static VkDeviceMemory alloc_memory(VkDeviceSize size, uint32_t type, const void *next)
{
   VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .pNext = next, .allocationSize = size, .memoryTypeIndex = type };
   VkDeviceMemory mem;
   CK(vkAllocateMemory(dev, &ai, NULL, &mem));
   return mem;
}

static void pattern(VkDeviceMemory mem, unsigned char value, size_t size, int check)
{
   unsigned char *p;
   CK(vkMapMemory(dev, mem, 0, size, 0, (void **)&p));
   if (check) {
      for (size_t i = 0; i < size; i++)
         if (p[i] != value) {
            fprintf(stderr, "memory pattern mismatch at %zu: %u != %u\n", i, p[i], value);
            exit(1);
         }
   } else {
      memset(p, value, size);
   }
   vkUnmapMemory(dev, mem);
}

struct worker { unsigned id; int failed; };

static void *allocation_worker(void *data)
{
   struct worker *w = data;
   for (unsigned round = 0; round < 32; round++) {
      struct buf b = mkbuf((w->id + 1) * 262144, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
      volatile uint32_t *p = b.p;
      uint32_t value = 0x12340000u | (w->id << 8) | round;
      p[0] = value;
      p[b.size / 4 - 1] = ~value;
      if (p[0] != value || p[b.size / 4 - 1] != ~value)
         w->failed = 1;
      freebuf(&b);
   }
   return NULL;
}

static void sync_fanout(void)
{
   struct buf b[3];
   VkCommandBuffer cbs[3];
   VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 3 };
   CK(vkAllocateCommandBuffers(dev, &ai, cbs));
   for (unsigned i = 0; i < 3; i++) {
      b[i] = mkbuf(4096, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
      VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
         .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT };
      CK(vkBeginCommandBuffer(cbs[i], &bi));
      vkCmdFillBuffer(cbs[i], b[i].b, 0, VK_WHOLE_SIZE, 0x12340000u + i);
      barrier(cbs[i], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
              VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
              VK_ACCESS_HOST_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
      CK(vkEndCommandBuffer(cbs[i]));
   }
   VkSemaphore sems[8];
   VkPipelineStageFlags stages[8];
   VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
   for (unsigned i = 0; i < 8; i++) {
      CK(vkCreateSemaphore(dev, &sci, NULL, &sems[i]));
      stages[i] = VK_PIPELINE_STAGE_TRANSFER_BIT;
   }
   VkFence fence;
   VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
   CK(vkCreateFence(dev, &fi, NULL, &fence));
   for (unsigned round = 0; round < 8; round++) {
      /* Repeated command buffer within one submit exercises deferred replay protection. */
      VkCommandBuffer first[3] = { cbs[0], cbs[1], cbs[0] };
      VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO,
         .commandBufferCount = 3, .pCommandBuffers = first,
         .signalSemaphoreCount = 8, .pSignalSemaphores = sems };
      CK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
      si = (VkSubmitInfo){ VK_STRUCTURE_TYPE_SUBMIT_INFO,
         .commandBufferCount = 1, .pCommandBuffers = &cbs[2],
         .waitSemaphoreCount = 8, .pWaitSemaphores = sems, .pWaitDstStageMask = stages };
      CK(vkQueueSubmit(q, 1, &si, fence));
      CK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull));
      CK(vkResetFences(dev, 1, &fence));
      for (unsigned i = 0; i < 3; i++)
         for (unsigned j = 0; j < b[i].size / 4; j++)
            if (((volatile uint32_t *)b[i].p)[j] != 0x12340000u + i)
               exit(1);
   }
   vkDestroyFence(dev, fence, NULL);
   for (unsigned i = 0; i < 8; i++)
      vkDestroySemaphore(dev, sems[i], NULL);
   vkFreeCommandBuffers(dev, pool, 3, cbs);
   for (unsigned i = 0; i < 3; i++)
      freebuf(&b[i]);
   puts("sync_fanout_and_intrasubmit_replay PASS");
}

int main(void)
{
   init();
   vkDestroyCommandPool(dev, pool, NULL);
   vkDestroyDevice(dev, NULL);
   VkPhysicalDeviceZeroInitializeDeviceMemoryFeaturesEXT zero = {
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ZERO_INITIALIZE_DEVICE_MEMORY_FEATURES_EXT };
   VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &zero };
   vkGetPhysicalDeviceFeatures2(pd, &features);
   if (!zero.zeroInitializeDeviceMemory)
      return 2;
   const char *extensions[] = { VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
                               VK_EXT_ZERO_INITIALIZE_DEVICE_MEMORY_EXTENSION_NAME };
   float priority = 1;
   VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
      .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &priority };
   VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &zero,
      .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi,
      .enabledExtensionCount = 2, .ppEnabledExtensionNames = extensions };
   CK(vkCreateDevice(pd, &di, NULL, &dev));
   vkGetDeviceQueue(dev, 0, 0, &q);
   VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
      .queueFamilyIndex = 0, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT };
   CK(vkCreateCommandPool(dev, &pi, NULL, &pool));
   const VkDeviceSize size = 1048576;
   struct buf sample = mkbuf(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
   VkMemoryRequirements req;
   vkGetBufferMemoryRequirements(dev, sample.b, &req);
   uint32_t type = memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   memset(sample.p, 0xa5, size);
   freebuf(&sample);

   VkMemoryAllocateFlagsInfo flags = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
      .flags = VK_MEMORY_ALLOCATE_ZERO_INITIALIZE_BIT_EXT };
   VkDeviceMemory mem = alloc_memory(req.size, type, &flags);
   pattern(mem, 0, size, 1);
   vkFreeMemory(dev, mem, NULL);
   puts("zero_initialized_allocation_after_poison PASS");

   VkExportMemoryAllocateInfo ei = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
      .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
   mem = alloc_memory(req.size, type, &ei);
   pattern(mem, 0x69, size, 0);
   PFN_vkGetMemoryFdKHR getfd = (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(dev, "vkGetMemoryFdKHR");
   if (!getfd)
      return 3;
   VkMemoryGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
      .memory = mem, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
   int fd = -1;
   CK(getfd(dev, &gi, &fd));
   vkFreeMemory(dev, mem, NULL);
   VkDeviceMemory other = alloc_memory(req.size, type, NULL);
   pattern(other, 0xc3, size, 0);
   VkImportMemoryFdInfoKHR ii = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,
      .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, .fd = fd };
   VkDeviceMemory imported = alloc_memory(req.size, type, &ii);
   pattern(imported, 0x69, size, 1);
   vkFreeMemory(dev, imported, NULL);
   vkFreeMemory(dev, other, NULL);
   puts("exported_memory_does_not_alias_reused_memory PASS");

   pthread_t threads[4];
   struct worker workers[4];
   for (unsigned i = 0; i < 4; i++) {
      workers[i] = (struct worker){ .id = i };
      if (pthread_create(&threads[i], NULL, allocation_worker, &workers[i]))
         return 4;
   }
   for (unsigned i = 0; i < 4; i++) {
      pthread_join(threads[i], NULL);
      if (workers[i].failed)
         return 5;
   }
   puts("parallel_allocation_isolation PASS");
   sync_fanout();
   CK(vkDeviceWaitIdle(dev));
   vkDestroyCommandPool(dev, pool, NULL);
   vkDestroyDevice(dev, NULL);
   vkDestroyInstance(inst, NULL);
   return 0;
}
