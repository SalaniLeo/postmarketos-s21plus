/* Implicit Vulkan layer for gamescope's DRM backend: report the display node card0 (t2s_drm,
 * 226:0) as the GPU's DRM primary node. The GPU (panfrost card1) has no KMS; gamescope opens the
 * KMS device named by VkPhysicalDeviceDrmPropertiesEXT. Enabled only with T2S_GS_CARD0=1. */
#include <string.h>
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>

static PFN_vkGetInstanceProcAddr next_gipa;
static PFN_vkGetDeviceProcAddr next_gdpa;
static PFN_vkGetPhysicalDeviceProperties2 next_p2, next_p2k;
static VkInstance inst;

static void fix(VkPhysicalDeviceProperties2 *p)
{
	for (VkBaseOutStructure *s = p->pNext; s; s = s->pNext)
		if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT) {
			VkPhysicalDeviceDrmPropertiesEXT *d = (void *)s;
			d->hasPrimary = VK_TRUE;
			d->primaryMajor = 226;
			d->primaryMinor = 0;
		}
}

static VKAPI_ATTR void VKAPI_CALL p2(VkPhysicalDevice pd, VkPhysicalDeviceProperties2 *p)
{
	next_p2(pd, p);
	fix(p);
}

static VKAPI_ATTR void VKAPI_CALL p2k(VkPhysicalDevice pd, VkPhysicalDeviceProperties2 *p)
{
	next_p2k(pd, p);
	fix(p);
}

static VKAPI_ATTR VkResult VKAPI_CALL create_instance(const VkInstanceCreateInfo *ci,
		const VkAllocationCallbacks *a, VkInstance *out)
{
	VkLayerInstanceCreateInfo *li = (void *)ci->pNext;
	while (li && !(li->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && li->function == VK_LAYER_LINK_INFO))
		li = (void *)li->pNext;
	if (!li)
		return VK_ERROR_INITIALIZATION_FAILED;
	PFN_vkGetInstanceProcAddr gipa = li->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	li->u.pLayerInfo = li->u.pLayerInfo->pNext;
	VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(ci, a, out);
	if (r != VK_SUCCESS)
		return r;
	next_gipa = gipa;
	inst = *out;
	next_p2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(*out, "vkGetPhysicalDeviceProperties2");
	next_p2k = (PFN_vkGetPhysicalDeviceProperties2)gipa(*out, "vkGetPhysicalDeviceProperties2KHR");
	return r;
}

static VKAPI_ATTR VkResult VKAPI_CALL create_device(VkPhysicalDevice pd, const VkDeviceCreateInfo *ci,
		const VkAllocationCallbacks *a, VkDevice *out)
{
	VkLayerDeviceCreateInfo *li = (void *)ci->pNext;
	while (li && !(li->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && li->function == VK_LAYER_LINK_INFO))
		li = (void *)li->pNext;
	if (!li)
		return VK_ERROR_INITIALIZATION_FAILED;
	PFN_vkGetInstanceProcAddr gipa = li->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	next_gdpa = li->u.pLayerInfo->pfnNextGetDeviceProcAddr;
	li->u.pLayerInfo = li->u.pLayerInfo->pNext;
	return ((PFN_vkCreateDevice)gipa(inst, "vkCreateDevice"))(pd, ci, a, out);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL t2s_gdpa(VkDevice d, const char *n)
{
	if (!strcmp(n, "vkGetDeviceProcAddr"))
		return (PFN_vkVoidFunction)t2s_gdpa;
	return next_gdpa(d, n);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL t2s_gipa(VkInstance i, const char *n)
{
	if (!strcmp(n, "vkGetInstanceProcAddr"))
		return (PFN_vkVoidFunction)t2s_gipa;
	if (!strcmp(n, "vkCreateInstance"))
		return (PFN_vkVoidFunction)create_instance;
	if (!strcmp(n, "vkCreateDevice"))
		return (PFN_vkVoidFunction)create_device;
	if (!strcmp(n, "vkGetDeviceProcAddr"))
		return (PFN_vkVoidFunction)t2s_gdpa;
	if (!strcmp(n, "vkGetPhysicalDeviceProperties2") && next_p2)
		return (PFN_vkVoidFunction)p2;
	if (!strcmp(n, "vkGetPhysicalDeviceProperties2KHR") && next_p2k)
		return (PFN_vkVoidFunction)p2k;
	return next_gipa ? next_gipa(i, n) : NULL;
}
