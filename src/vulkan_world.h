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
/* The eye pass must be active. The vertex buffer stores a VrWorldVertex triangle
   list. The matrix is column-major with Vulkan clip-space depth and Y. */
void vr_vulkan_world_draw(const VrVulkanWorld *world, VkCommandBuffer commands, VkExtent2D extent,
    VkBuffer vertices, uint32_t count, VkDescriptorSet atlas, const float view_projection[16]);

#endif
