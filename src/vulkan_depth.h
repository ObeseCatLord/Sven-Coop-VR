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

VkSampleCountFlagBits vr_vulkan_msaa_setting(void);
/* Wait for the preceding submission to this view before reusing its attachments. */
VkResult vr_vulkan_render_targets_create(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned,
    const VrVulkanDevice *device, const VrVulkanEye *eye, bool density, VkSampleCountFlagBits samples);
void vr_vulkan_render_targets_destroy(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned);

#endif
