#include "vulkan_depth.h"
#include <stdlib.h>
#include <string.h>

VkSampleCountFlagBits vr_vulkan_msaa_setting(void)
{
    const char *setting = getenv("SVENVR_MSAA");
    if (!setting) return VK_SAMPLE_COUNT_1_BIT;
    if (!strcmp(setting, "8")) return VK_SAMPLE_COUNT_8_BIT;
    if (!strcmp(setting, "4")) return VK_SAMPLE_COUNT_4_BIT;
    if (!strcmp(setting, "2")) return VK_SAMPLE_COUNT_2_BIT;
    return VK_SAMPLE_COUNT_1_BIT;
}

static bool supports_attachment(VkPhysicalDevice physical, const VkImageCreateInfo *image)
{
    VkImageFormatProperties limits;
    return vkGetPhysicalDeviceImageFormatProperties(physical, image->format, image->imageType,
        image->tiling, image->usage, image->flags, &limits) == VK_SUCCESS &&
        image->extent.width <= limits.maxExtent.width && image->extent.height <= limits.maxExtent.height &&
        (limits.sampleCounts & image->samples);
}

static void destroy_attachment(VkDevice device, VrVulkanAttachment *attachment)
{
    if (attachment->view) vkDestroyImageView(device, attachment->view, NULL);
    if (attachment->image) vkDestroyImage(device, attachment->image, NULL);
    if (attachment->memory) vkFreeMemory(device, attachment->memory, NULL);
    *attachment = (VrVulkanAttachment){0};
}

static VkResult make_attachment(VrVulkanAttachment *target, const VrVulkanDevice *device,
    const VkImageCreateInfo *image, VkImageAspectFlags aspect)
{
    VkDevice logical = device->binding.device;
    VrVulkanAttachment pending = {0};
    VkResult result = vkCreateImage(logical, image, NULL, &pending.image);
    if (result != VK_SUCCESS) return result;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(logical, pending.image, &requirements);
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(device->binding.physicalDevice, &properties);
    uint32_t memory = properties.memoryTypeCount;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (1u << i))) continue;
        VkMemoryPropertyFlags flags = properties.memoryTypes[i].propertyFlags;
        if (!(flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) continue;
        if (flags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) {
            if (!(image->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT)) continue;
            memory = i;
            break;
        }
        if (memory == properties.memoryTypeCount) memory = i;
    }
    if (memory == properties.memoryTypeCount) {
        result = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    VkMemoryAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = memory};
    result = vkAllocateMemory(logical, &allocate, NULL, &pending.memory);
    if (result != VK_SUCCESS) goto fail;
    result = vkBindImageMemory(logical, pending.image, pending.memory, 0);
    if (result != VK_SUCCESS) goto fail;
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = pending.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = image->format,
        .subresourceRange = {aspect, 0, 1, 0, 1}};
    result = vkCreateImageView(logical, &view, NULL, &pending.view);
    if (result != VK_SUCCESS) goto fail;
    *target = pending;
    return VK_SUCCESS;

fail:
    destroy_attachment(logical, &pending);
    return result;
}

static VkResult make_multisampled_color(VrVulkanAttachment *color, const VrVulkanDevice *device,
    VkFormat format, VkExtent2D extent, bool subsampled, VkSampleCountFlagBits samples)
{
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = subsampled ? VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT : 0,
        .imageType = VK_IMAGE_TYPE_2D, .format = format,
        .extent = {extent.width, extent.height, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = samples, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT};
    if (!supports_attachment(device->binding.physicalDevice, &image)) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    return make_attachment(color, device, &image, VK_IMAGE_ASPECT_COLOR_BIT);
}

static void destroy_depth(VrVulkanDepth *depth)
{
    if (depth->images)
        for (uint32_t i = 0; i < depth->count; ++i)
            destroy_attachment(depth->device, &depth->images[i]);
    free(depth->views);
    free(depth->images);
    *depth = (VrVulkanDepth){0};
}

static VkResult make_depth(VrVulkanDepth *depth, const VrVulkanDevice *device, VkExtent2D extent,
    uint32_t count, bool subsampled, VkSampleCountFlagBits samples)
{
    if (depth->device || !device->binding.device || !count || !extent.width || !extent.height)
        return VK_ERROR_INITIALIZATION_FAILED;
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = subsampled ? VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT : 0, .imageType = VK_IMAGE_TYPE_2D,
        .extent = {extent.width, extent.height, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = samples, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT};
    if (samples != VK_SAMPLE_COUNT_1_BIT) image.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
    const VkFormat formats[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM};
    for (unsigned i = 0; i < sizeof(formats)/sizeof(*formats); ++i) {
        image.format = formats[i];
        if (supports_attachment(device->binding.physicalDevice, &image)) break;
        image.format = VK_FORMAT_UNDEFINED;
    }
    if (image.format == VK_FORMAT_UNDEFINED) return VK_ERROR_FORMAT_NOT_SUPPORTED;

    VrVulkanDepth pending = {.device = device->binding.device, .format = image.format, .count = count,
        .images = calloc(count, sizeof(*pending.images)), .views = calloc(count, sizeof(*pending.views))};
    VkResult result = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!pending.images || !pending.views) goto fail;
    for (uint32_t i = 0; i < count; ++i) {
        result = make_attachment(&pending.images[i], device, &image, VK_IMAGE_ASPECT_DEPTH_BIT);
        if (result != VK_SUCCESS) goto fail;
        pending.views[i] = pending.images[i].view;
    }
    *depth = pending;
    return VK_SUCCESS;

fail:
    destroy_depth(&pending);
    return result;
}

VkResult vr_vulkan_render_targets_create(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned,
    const VrVulkanDevice *device, const VrVulkanEye *eye, bool density, VkSampleCountFlagBits samples)
{
    bool msaa = samples > VK_SAMPLE_COUNT_1_BIT;
    if (msaa) {
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(device->binding.physicalDevice, &properties);
        if (!(properties.limits.framebufferColorSampleCounts &
            properties.limits.framebufferDepthSampleCounts & samples))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    /* Each eye/scope waits on its own submission fence before recording the next pass. */
    VkResult result = make_depth(&owned->depth, device, eye->extent, msaa ? 1 : eye->count,
        eye->subsampled, samples);
    if (result != VK_SUCCESS) return result;
    if (msaa)
        result = make_multisampled_color(&owned->color, device, eye->color_format,
            eye->extent, eye->subsampled, samples);
    if (result == VK_SUCCESS) {
        const VrVulkanEyeTargetInfo info = {
            .density_features = device->density,
            .max_density_texel = device->max_density_texel,
            .density_format = density ? VR_VULKAN_DENSITY_FORMAT : VK_FORMAT_UNDEFINED,
            .density_layout = VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT,
            .samples = samples, .multisampled_color = owned->color.view,
            .depth_format = owned->depth.format, .depth_views = owned->depth.views,
        };
        result = vr_vulkan_eye_targets_create(targets, device->binding.device, eye, &info);
    }
    if (result != VK_SUCCESS) vr_vulkan_render_targets_destroy(targets, owned);
    return result;
}

void vr_vulkan_render_targets_destroy(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned)
{
    vr_vulkan_eye_targets_destroy(targets);
    destroy_attachment(owned->depth.device, &owned->color);
    destroy_depth(&owned->depth);
}
