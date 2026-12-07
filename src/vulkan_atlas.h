#ifndef SVENVR_VULKAN_ATLAS_H
#define SVENVR_VULKAN_ATLAS_H

#include "vulkan_upload.h"

typedef struct {
    VkDevice device;
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkSampler sampler;
    VkDescriptorSetLayout layout;
    VkDescriptorPool pool;
    VkDescriptorSet descriptor;
    VrVulkanUpload staging;
} VrVulkanAtlas;

VkResult vr_vulkan_atlas_create(VrVulkanAtlas *atlas, const VrVulkanDevice *device,
    uint32_t width, uint32_t height, const unsigned char *rgba);
void vr_vulkan_atlas_retire_upload(VrVulkanAtlas *atlas);
/* Wait for queued draws before destroying the atlas. */
void vr_vulkan_atlas_destroy(VrVulkanAtlas *atlas);

#endif
