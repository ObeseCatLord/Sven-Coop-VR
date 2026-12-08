#ifndef SVENVR_VULKAN_WORLD_H
#define SVENVR_VULKAN_WORLD_H

#include "vulkan_foveation.h"
#include "bsp_world.h"
#include "world_brush.h"
#include "world_sprite.h"
#include "world_camera.h"

typedef struct { float position[3]; uint32_t rgba; } VrVulkanParticle;

typedef struct {
    float styles[VrLightStyleCount];
    VrDynamicLights dynamic;
    uint32_t sky_size[4];
    float brush_rows[VrWorldMaxBrushInstances][3][4];
    VrVulkanParticle particles[VrParticleMaxCount];
    VrTracerSample tracers[VrTracerMaxCount];
} VrWorldLighting;

typedef struct {
    VkDevice device;
    VkPipeline pipelines[VrBrushBlendCount];
    VkPipelineLayout layout;
} VrVulkanWorld;

VkResult vr_vulkan_world_create(VrVulkanWorld *world, const VrVulkanEyeTargets *targets,
    VkDescriptorSetLayout atlas);
void vr_vulkan_world_destroy(VrVulkanWorld *world);
/* Start an eye pass with a shared vertex buffer and material atlas. */
void vr_vulkan_world_bind(const VrVulkanWorld *world, VkCommandBuffer commands, VkExtent2D extent,
    VkBuffer vertices, VkDescriptorSet atlas, VrBrushBlend blend);
void vr_vulkan_world_matrix(const VrVulkanWorld *world, VkCommandBuffer commands, const float matrix[16]);
void vr_vulkan_world_eye_origin(const VrVulkanWorld *world, VkCommandBuffer commands, const float origin[3], int animation_tick);
void vr_vulkan_world_material(const VrVulkanWorld *world, VkCommandBuffer commands, float time,
    const VrBrushInstance *brush, float wave_height);
void vr_vulkan_world_sprite(const VrVulkanWorld *world, VkCommandBuffer commands, const float tile[4],
    float opacity, const float tint[3], VrBrushBlend blend, const VrBeamSpan *beam);
void vr_vulkan_world_particles(const VrVulkanWorld *world, VkCommandBuffer commands, bool tracers);
void vr_vulkan_world_scope_mask(const VrVulkanWorld *world, VkCommandBuffer commands);
void vr_vulkan_world_fog(const VrVulkanWorld *world, VkCommandBuffer commands, const float fog[4]);
void vr_vulkan_world_light(const VrVulkanWorld *world, VkCommandBuffer commands, const VrFlashlight *light);

#endif
