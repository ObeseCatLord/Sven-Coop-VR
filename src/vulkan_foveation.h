#ifndef SVEN_VR_VULKAN_FOVEATION_H
#define SVEN_VR_VULKAN_FOVEATION_H

#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#include "foveation.h"
#include <openxr/openxr_platform.h>

typedef struct {
    VkImage color, density;
    VkExtent2D density_extent;
} VrVulkanEyeImage;

typedef struct {
    XrSwapchain handle;
    VrVulkanEyeImage *images;
    uint32_t count;
} VrVulkanEye;

/* The backend must enable fragment density maps on the Vulkan device and use
 * the returned density image as an attachment. Pass subsampled only when the
 * META swapchain extension is enabled and the backend supports that layout. */
XrResult vr_vulkan_eye_create(VrVulkanEye *eye, const VrFoveation *profile,
    XrSession session, int64_t format, uint32_t width, uint32_t height, bool subsampled);
void vr_vulkan_eye_destroy(VrVulkanEye *eye);

#endif
