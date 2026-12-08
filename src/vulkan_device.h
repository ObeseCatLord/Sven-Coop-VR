#ifndef SVENVR_VULKAN_DEVICE_H
#define SVENVR_VULKAN_DEVICE_H

#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <stdbool.h>

#define VR_VULKAN_DENSITY_FORMAT VK_FORMAT_R8G8_UNORM

typedef struct {
    XrGraphicsBindingVulkan2KHR binding;
    VkQueue queue;
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT density;
    VkExtent2D max_density_texel;
    bool allow_subsampled;
} VrVulkanDevice;

/* The XR instance must enable XR_KHR_vulkan_enable2. Allow subsampled images
   only if the renderer can consume them and enabled the XR META extension. */
XrResult vr_vulkan_device_create(VrVulkanDevice *device, XrInstance instance, XrSystemId system,
    bool request_density, bool allow_subsampled, VkResult *vulkan_result);
VkFormat vr_vulkan_color_format(const int64_t *formats, uint32_t count);
/* Release renderer resources and the XR session before destroying the device. */
void vr_vulkan_device_destroy(VrVulkanDevice *device);

#endif
