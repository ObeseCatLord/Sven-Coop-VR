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
void vr_vulkan_world_matrix(const VrVulkanWorld *world, VkCommandBuffer commands, const float matrix[16]);
void vr_vulkan_world_eye_origin(const VrVulkanWorld *world, VkCommandBuffer commands, const float origin[3]);

#endif
