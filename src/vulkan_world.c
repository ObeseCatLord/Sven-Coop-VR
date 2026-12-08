#include "vulkan_world.h"
#include "scope_view.h"
#include "bsp_world.h"
#include "vr_world_vert.h"
#include "vr_world_frag.h"
#include <string.h>

_Static_assert(offsetof(VrWorldLighting, brush_rows) == 1568, "Lighting storage buffer layout");

enum { WorldPushStages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT };

VkResult vr_vulkan_world_create(VrVulkanWorld *world, const VrVulkanEyeTargets *targets,
    VkDescriptorSetLayout atlas)
{
    if (world->device || !targets->device || !targets->pass || !atlas) return VK_ERROR_INITIALIZATION_FAILED;
    VkDevice device = targets->device;
    VkShaderModule modules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VrVulkanWorld created = {.device = device};
    VkShaderModuleCreateInfo shader = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof(vr_world_vert), .pCode = vr_world_vert};
    VkResult result = vkCreateShaderModule(device, &shader, NULL, &modules[0]);
    if (result != VK_SUCCESS) goto done;
    shader.codeSize = sizeof(vr_world_frag);
    shader.pCode = vr_world_frag;
    result = vkCreateShaderModule(device, &shader, NULL, &modules[1]);
    if (result != VK_SUCCESS) goto done;
    const VkPushConstantRange push = {.stageFlags = WorldPushStages, .size = 32*sizeof(float)};
    VkPipelineLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &atlas,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &push};
    result = vkCreatePipelineLayout(device, &layout, NULL, &created.layout);
    if (result != VK_SUCCESS) goto done;

    const VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = modules[0], .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = modules[1], .pName = "main"},
    };
    const VkVertexInputBindingDescription binding = {.stride = sizeof(VrWorldVertex)};
    const VkVertexInputAttributeDescription attributes[] = {
        {.location = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VrWorldVertex, position)},
        {.location = 1, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(VrWorldVertex, color)},
        {.location = 2, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(VrWorldVertex, uv)},
        {.location = 3, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = offsetof(VrWorldVertex, tile)},
        {.location = 4, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(VrWorldVertex, light_uv)},
        {.location = 5, .format = VK_FORMAT_R32_SFLOAT, .offset = offsetof(VrWorldVertex, light_stride)},
        {.location = 6, .format = VK_FORMAT_R8G8B8A8_UINT, .offset = offsetof(VrWorldVertex, light_styles)},
        {.location = 7, .format = VK_FORMAT_R32_UINT, .offset = offsetof(VrWorldVertex, animation)},
    };
    VkPipelineVertexInputStateCreateInfo input = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = sizeof(attributes)/sizeof(*attributes),
        .pVertexAttributeDescriptions = attributes};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo viewport = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo samples = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo depth = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = targets->depth,
        .depthWriteEnable = targets->depth, .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL};
    VkPipelineColorBlendAttachmentState rgba = {.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    VkPipelineColorBlendStateCreateInfo blend = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &rgba};
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = states};
    VkGraphicsPipelineCreateInfo pipeline = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &input, .pInputAssemblyState = &assembly,
        .pViewportState = &viewport, .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pDepthStencilState = &depth, .pColorBlendState = &blend, .pDynamicState = &dynamic,
        .layout = created.layout, .renderPass = targets->pass};
    for (VrBrushBlend mode = VrBrushOpaque; mode < VrBrushBlendCount; ++mode) {
        depth.depthWriteEnable = targets->depth && mode == VrBrushOpaque;
        rgba.blendEnable = mode != VrBrushOpaque;
        rgba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        rgba.dstColorBlendFactor = mode == VrBrushAdditive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        rgba.srcAlphaBlendFactor = mode == VrBrushAdditive ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE;
        rgba.dstAlphaBlendFactor = mode == VrBrushAdditive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline, NULL, &created.pipelines[mode]);
        if (result != VK_SUCCESS) break;
    }

done:
    for (unsigned i = 0; i < 2; ++i)
        if (modules[i]) vkDestroyShaderModule(device, modules[i], NULL);
    if (result == VK_SUCCESS) *world = created;
    else vr_vulkan_world_destroy(&created);
    return result;
}

void vr_vulkan_world_destroy(VrVulkanWorld *world)
{
    for (unsigned i = 0; i < VrBrushBlendCount; ++i)
        if (world->pipelines[i]) vkDestroyPipeline(world->device, world->pipelines[i], NULL);
    if (world->layout) vkDestroyPipelineLayout(world->device, world->layout, NULL);
    *world = (VrVulkanWorld){0};
}

void vr_vulkan_world_bind(const VrVulkanWorld *world, VkCommandBuffer commands, VkExtent2D extent,
    VkBuffer vertices, VkDescriptorSet atlas, VrBrushBlend blend)
{
    VkViewport viewport = {.width = extent.width, .height = extent.height, .maxDepth = 1};
    VkRect2D scissor = {.extent = extent};
    VkDeviceSize offset = 0;
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, world->pipelines[blend]);
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &scissor);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, world->layout, 0, 1, &atlas, 0, NULL);
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices, &offset);
}

void vr_vulkan_world_matrix(const VrVulkanWorld *world, VkCommandBuffer commands, const float matrix[16])
{
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 0, 16*sizeof(float), matrix);
}

void vr_vulkan_world_eye_origin(const VrVulkanWorld *world, VkCommandBuffer commands, const float origin[3], int animation_tick)
{
    const float value[4] = {origin[0], origin[1], origin[2], (float)animation_tick};
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 16*sizeof(float), sizeof(value), value);
}

void vr_vulkan_world_material(const VrVulkanWorld *world, VkCommandBuffer commands, float time,
    const VrBrushInstance *brush, float wave_height)
{
    /* The last word holds either a wave height for the vertex shader or brush RGB. */
    enum { Textured, Additive, SolidColor };
    struct { float time, opacity; uint32_t mode; union { uint32_t color; float wave; } extra; } value = {
        .time = time, .opacity = 1, .mode = Textured, .extra.wave = wave_height};
    if (brush) {
        value.opacity = brush->blend == VrBrushOpaque ? 1 : brush->opacity;
        if (brush->blend == VrBrushAdditive) value.mode = Additive;
        if (brush->solid_color) {
            value.mode = SolidColor;
            value.extra.color = (uint32_t)brush->color[0] | (uint32_t)brush->color[1] << 8 |
                (uint32_t)brush->color[2] << 16;
        }
    }
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 20*sizeof(float), sizeof(value), &value);
}

void vr_vulkan_world_sprite(const VrVulkanWorld *world, VkCommandBuffer commands, const float tile[4],
    float opacity, const float tint[3], VrBrushBlend blend, const VrBeamSpan *beam)
{
    enum { SpriteMode = 3, BeamMode };
    const struct { float time, opacity; uint32_t mode; float repeat; } material = {
        .time = beam ? beam->phase : 0, .opacity = opacity, .mode = beam ? BeamMode : SpriteMode,
        .repeat = beam ? beam->repeat : 0};
    uint32_t blend_and_shade = blend;
    if (beam) {
        blend_and_shade |= (uint32_t)(255*beam->brightness[0] + .5f) << 8;
        blend_and_shade |= (uint32_t)(255*beam->brightness[1] + .5f) << 16;
        if (beam->shade_across) blend_and_shade |= 1u << 24;
    }
    const struct { float tint[3]; uint32_t blend; } color = {{tint[0], tint[1], tint[2]}, blend_and_shade};
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 16*sizeof(float), 4*sizeof(float), tile);
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 20*sizeof(float), sizeof(material), &material);
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 28*sizeof(float), sizeof(color), &color);
}

_Static_assert(sizeof(VrVulkanParticle) == 16 && offsetof(VrWorldLighting, particles) == 50720,
    "Particle storage layout must match the world vertex shader");

_Static_assert(sizeof(VrTracerSample) == 32 && offsetof(VrTracerSample, end) == 16 &&
    offsetof(VrWorldLighting, tracers) == 83488, "Tracer storage layout must match the world vertex shader");

void vr_vulkan_world_particles(const VrVulkanWorld *world, VkCommandBuffer commands, bool tracers)
{
    enum { ParticleMode = 6, TracerMode = 7 };
    const struct { float time, opacity; uint32_t mode, extra; } material = {
        .mode = tracers ? TracerMode : ParticleMode};
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 20*sizeof(float), sizeof(material), &material);
}

void vr_vulkan_world_scope_mask(const VrVulkanWorld *world, VkCommandBuffer commands)
{
    enum { ScopeMaskMode = 5 };
    const struct { float inner_radius, opacity; uint32_t mode, extra; } material = {
        .inner_radius = VR_SCOPE_RING_INNER, .mode = ScopeMaskMode};
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 20*sizeof(float), sizeof(material), &material);
}

void vr_vulkan_world_fog(const VrVulkanWorld *world, VkCommandBuffer commands, const float fog[4])
{
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 24*sizeof(float),
        4*sizeof(float), fog);
}

void vr_vulkan_world_light(const VrVulkanWorld *world, VkCommandBuffer commands, const VrFlashlight *light)
{
    struct { float origin[3]; uint32_t beam; } value = {.beam = vr_world_flashlight_pack(light)};
    if (value.beam) memcpy(value.origin, light->origin, sizeof(value.origin));
    vkCmdPushConstants(commands, world->layout, WorldPushStages, 28*sizeof(float), sizeof(value), &value);
}
