#ifndef SVENVR_VULKAN_WORLD_H
#define SVENVR_VULKAN_WORLD_H

#include "vulkan_foveation.h"

typedef struct {
    VkDevice device;
    VkPipeline pipeline;
    VkPipelineLayout layout;
} VrVulkanWorld;

VkResult vr_vulkan_world_create(VrVulkanWorld *world, const VrVulkanEyeTargets *targets,
    VkDescriptorSetLayout atlas);
void vr_vulkan_world_destroy(VrVulkanWorld *world);
/* Start an eye pass with a shared vertex buffer and material atlas. */
void vr_vulkan_world_bind(const VrVulkanWorld *world, VkCommandBuffer commands, VkExtent2D extent,
    VkBuffer vertices, VkDescriptorSet atlas);
void vr_vulkan_world_draw(const VrVulkanWorld *world, VkCommandBuffer commands, uint32_t first,
    uint32_t count, const float view_projection[16]);

#endif
