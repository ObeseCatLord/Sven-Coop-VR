#ifndef SVENVR_VULKAN_DEPTH_H
#define SVENVR_VULKAN_DEPTH_H
#include "vulkan_device.h"
#include "vulkan_foveation.h"

typedef struct {
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
} VrVulkanAttachment;

typedef struct {
    VkDevice device;
    VrVulkanAttachment depth;
    VrVulkanAttachment color;
} VrVulkanAttachments;

typedef struct {
    XrSwapchain handle;
    VrXrImageWait image_wait;
    VkDevice device;
    VkFormat format;
    VkImageView *views;
    uint32_t count;
} VrVulkanDepthSwapchain;

XrResult vr_vulkan_depth_swapchain_create(VrVulkanDepthSwapchain *depth, XrSession session,
    const VrVulkanDevice *device, const VrVulkanEye *eye, VkResult *vk);
void vr_vulkan_depth_swapchain_destroy(VrVulkanDepthSwapchain *depth);
VkResult vr_vulkan_render_targets_with_depth(VrVulkanEyeTargets *targets, const VrVulkanDevice *device,
    const VrVulkanEye *eye, bool density, const VrVulkanDepthSwapchain *depth);

VkSampleCountFlagBits vr_vulkan_msaa_setting(void);
/* Wait for the preceding submission to this view before reusing its attachments. */
VkResult vr_vulkan_render_targets_create(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned,
    const VrVulkanDevice *device, const VrVulkanEye *eye, bool density, VkSampleCountFlagBits samples);
void vr_vulkan_render_targets_destroy(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned);

#endif
