#include "eye_mask.h"
#include "vulkan_foveation.h"

#include <limits.h>

#include <stdlib.h>

static VkResult eye_render_pass(VrVulkanEyeTargets *targets, VkFormat color_format,
    const VrVulkanEyeTargetInfo *info)
{
    bool msaa = info->multisampled_color != VK_NULL_HANDLE;
    uint32_t resolve_index = 1u + targets->depth;
    uint32_t density_index = resolve_index + msaa;
    bool foveated = info->density_format != VK_FORMAT_UNDEFINED;
    VkAttachmentDescription attachments[4] = {
        {.format = color_format, .samples = targets->samples,
         .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
         .storeOp = msaa ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
         .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
         .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
         .initialLayout = msaa ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
         .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
    };
    if (targets->depth)
        attachments[1] = (VkAttachmentDescription){
            .format = info->depth_format, .samples = targets->samples,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = targets->depth_count ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = targets->depth_count ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
            .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        };
    if (msaa) attachments[resolve_index] = (VkAttachmentDescription){
        .format = color_format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    if (foveated) attachments[density_index] = (VkAttachmentDescription){
        .format = info->density_format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = info->density_layout, .finalLayout = info->density_layout,
    };
    VkAttachmentReference color = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depth = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkAttachmentReference resolve = {resolve_index, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1, .pColorAttachments = &color,
        .pDepthStencilAttachment = targets->depth ? &depth : NULL,
        .pResolveAttachments = msaa ? &resolve : NULL,
    };
    VkRenderPassFragmentDensityMapCreateInfoEXT foveation = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_FRAGMENT_DENSITY_MAP_CREATE_INFO_EXT,
        .fragmentDensityMapAttachment = {density_index, info->density_layout},
    };
    VkRenderPassCreateInfo create = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .pNext = foveated ? &foveation : NULL,
        .attachmentCount = density_index + (foveated ? 1 : 0), .pAttachments = attachments,
        .subpassCount = 1, .pSubpasses = &subpass,
    };
    VkRenderPass handle;
    VkResult result = vkCreateRenderPass(targets->device, &create, NULL, &handle);
    if (result == VK_SUCCESS) targets->pass = handle;
    return result;
}

static VkResult image_view(VkDevice device, VkImage image, VkFormat format,
    VkImageViewCreateFlags flags, VkImageView *view)
{
    VkImageViewCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .flags = flags, .image = image, .format = format,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageView handle;
    VkResult result = vkCreateImageView(device, &info, NULL, &handle);
    if (result == VK_SUCCESS) *view = handle;
    return result;
}

VkResult vr_vulkan_eye_targets_create(VrVulkanEyeTargets *targets, VkDevice device,
    const VrVulkanEye *eye, const VrVulkanEyeTargetInfo *info)
{
    if (!targets || targets->device || !device || !eye || !eye->images || !eye->count ||
        !eye->extent.width || !eye->extent.height || eye->color_format == VK_FORMAT_UNDEFINED ||
        !info ||
        (info->depth_format != VK_FORMAT_UNDEFINED) != (info->depth_view || info->depth_count) ||
        (info->depth_count && (!info->depth_views || info->depth_view || eye->count > SIZE_MAX / info->depth_count)))
        return VK_ERROR_INITIALIZATION_FAILED;
    bool foveated = info->density_format != VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = info->samples ? info->samples : VK_SAMPLE_COUNT_1_BIT;
    bool msaa = info->multisampled_color != VK_NULL_HANDLE;
    if (msaa != (samples > VK_SAMPLE_COUNT_1_BIT) || (msaa && info->depth_count))
        return VK_ERROR_INITIALIZATION_FAILED;
    if (foveated && info->density_layout != VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT &&
        info->density_layout != VK_IMAGE_LAYOUT_GENERAL)
        return VK_ERROR_INITIALIZATION_FAILED;
    if ((eye->subsampled && !foveated) || (foveated && (!info->density_features.fragmentDensityMap ||
        (!eye->subsampled && !info->density_features.fragmentDensityMapNonSubsampledImages))))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    if (foveated && (!info->max_density_texel.width || !info->max_density_texel.height))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    for (uint32_t i = 0; i < eye->count; ++i)
        if (!eye->images[i].color || (foveated && (!eye->images[i].density ||
            !vr_vulkan_density_covers(eye->extent, eye->images[i].density_extent, info->max_density_texel))))
            return VK_ERROR_INITIALIZATION_FAILED;
    for (uint32_t i = 0; i < info->depth_count; ++i)
        if (!info->depth_views[i]) return VK_ERROR_INITIALIZATION_FAILED;

    VrVulkanEyeFramebuffer *images = calloc(eye->count, sizeof(*images));
    if (!images) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *targets = (VrVulkanEyeTargets){
        .device = device, .images = images, .extent = eye->extent, .count = eye->count,
        .depth = info->depth_format != VK_FORMAT_UNDEFINED, .samples = samples, .depth_count = info->depth_count,
    };
    VkResult result = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (info->depth_count) {
        targets->depth_framebuffers = calloc((size_t)eye->count * info->depth_count, sizeof(VkFramebuffer));
        if (!targets->depth_framebuffers) goto fail;
    }
    result = eye_render_pass(targets, eye->color_format, info);
    if (result != VK_SUCCESS) goto fail;
    VkImageViewCreateFlags density_flags = info->density_features.fragmentDensityMapDynamic ?
        VK_IMAGE_VIEW_CREATE_FRAGMENT_DENSITY_MAP_DYNAMIC_BIT_EXT : 0;
    for (uint32_t i = 0; i < eye->count; ++i) {
        result = image_view(device, eye->images[i].color, eye->color_format, 0, &images[i].color);
        if (result != VK_SUCCESS) goto fail;
        if (foveated) {
            result = image_view(device, eye->images[i].density, info->density_format,
                density_flags, &images[i].density);
            if (result != VK_SUCCESS) goto fail;
        }
        VkImageView views[4] = {msaa ? info->multisampled_color : images[i].color};
        uint32_t view_count = 1;
        if (targets->depth) views[view_count++] = info->depth_view;
        if (msaa) views[view_count++] = images[i].color;
        if (foveated) views[view_count++] = images[i].density;
        VkFramebufferCreateInfo framebuffer = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = targets->pass,
            .attachmentCount = view_count, .pAttachments = views,
            .width = eye->extent.width, .height = eye->extent.height, .layers = 1,
        };
        uint32_t combinations = info->depth_count ? info->depth_count : 1;
        for (uint32_t j = 0; j < combinations; ++j) {
            if (info->depth_count) views[1] = info->depth_views[j];
            VkFramebuffer handle;
            result = vkCreateFramebuffer(device, &framebuffer, NULL, &handle);
            if (result != VK_SUCCESS) goto fail;
            if (info->depth_count) targets->depth_framebuffers[(size_t)i * info->depth_count + j] = handle;
            else images[i].framebuffer = handle;
        }
    }
    return VK_SUCCESS;

fail:
    vr_vulkan_eye_targets_destroy(targets);
    return result;
}

void vr_vulkan_eye_targets_destroy(VrVulkanEyeTargets *targets)
{
    if (!targets || !targets->device) return;
    if (targets->depth_framebuffers) {
        size_t count = (size_t)targets->count * targets->depth_count;
        for (size_t i = 0; i < count; ++i)
            if (targets->depth_framebuffers[i])
                vkDestroyFramebuffer(targets->device, targets->depth_framebuffers[i], NULL);
        free(targets->depth_framebuffers);
    }
    for (uint32_t i = 0; i < targets->count; ++i) {
        VrVulkanEyeFramebuffer *image = &targets->images[i];
        if (image->framebuffer) vkDestroyFramebuffer(targets->device, image->framebuffer, NULL);
        if (image->density) vkDestroyImageView(targets->device, image->density, NULL);
        if (image->color) vkDestroyImageView(targets->device, image->color, NULL);
    }
    if (targets->pass) vkDestroyRenderPass(targets->device, targets->pass, NULL);
    free(targets->images);
    *targets = (VrVulkanEyeTargets){0};
}

bool vr_vulkan_eye_begin(const VrVulkanEyeTargets *targets, uint32_t image_index,
    VkCommandBuffer commands, VkClearColorValue color)
{
    return vr_vulkan_eye_begin_depth(targets, image_index, UINT32_MAX, commands, color);
}

bool vr_vulkan_eye_begin_depth(const VrVulkanEyeTargets *targets, uint32_t image_index,
    uint32_t depth_index, VkCommandBuffer commands, VkClearColorValue color)
{
    if (!targets || !targets->pass || image_index >= targets->count || !commands) return false;
    VkFramebuffer framebuffer = targets->images[image_index].framebuffer;
    if (targets->depth_count) {
        if (depth_index >= targets->depth_count) return false;
        framebuffer = targets->depth_framebuffers[(size_t)image_index * targets->depth_count + depth_index];
    }
    const VkClearValue clear[] = {{.color = color}, {.depthStencil = {1.0f, 0}}};
    VkRenderPassBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = targets->pass, .framebuffer = framebuffer,
        .renderArea = {.extent = targets->extent},
        .clearValueCount = targets->depth ? 2u : 1u, .pClearValues = clear,
    };
    vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    return true;
}


void vr_vulkan_eye_mask(VkCommandBuffer commands, VkExtent2D extent, float level)
{
    if (extent.width > INT_MAX || extent.height > INT_MAX) return;
    VrEyeMaskRect borders[4];
    unsigned count = vr_eye_mask_rects(borders, (int)extent.width, (int)extent.height, level);
    if (!count) return;

    VkClearRect rects[4];
    for (unsigned i = 0; i < count; ++i) {
        const VrEyeMaskRect *border = &borders[i];
        rects[i] = (VkClearRect){
            .rect = {{border->x, border->y}, {(uint32_t)border->width, (uint32_t)border->height}},
            .layerCount = 1,
        };
    }
    const VkClearAttachment color = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
        .colorAttachment = 0, .clearValue.color.float32 = {0, 0, 0, 1}};
    vkCmdClearAttachments(commands, 1, &color, count, rects);
}
