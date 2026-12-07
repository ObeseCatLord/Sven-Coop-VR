#ifndef SVENVR_VULKAN_DEPTH_H
#define SVENVR_VULKAN_DEPTH_H
#include "vulkan_device.h"

typedef struct {
    VkImage image;
    VkDeviceMemory memory;
} VrVulkanDepthImage;

typedef struct {
    VkDevice device;
    VkFormat format;
    VrVulkanDepthImage *images;
    VkImageView *views;
    uint32_t count;
} VrVulkanDepth;

VkResult vr_vulkan_depth_create(VrVulkanDepth *depth, const VrVulkanDevice *device,
    VkExtent2D extent, uint32_t count, bool subsampled);
void vr_vulkan_depth_destroy(VrVulkanDepth *depth);

#endif
