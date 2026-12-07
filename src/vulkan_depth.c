#include "vulkan_depth.h"
#include <stdlib.h>

static VkFormat depth_format(VkPhysicalDevice physical, VkImageCreateFlags flags, VkExtent2D extent)
{
    const VkFormat formats[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM};
    for (unsigned i = 0; i < sizeof(formats)/sizeof(*formats); ++i) {
        VkImageFormatProperties properties;
        if (vkGetPhysicalDeviceImageFormatProperties(physical, formats[i], VK_IMAGE_TYPE_2D,
            VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, flags,
            &properties) == VK_SUCCESS && properties.maxExtent.width >= extent.width &&
            properties.maxExtent.height >= extent.height && (properties.sampleCounts & VK_SAMPLE_COUNT_1_BIT))
            return formats[i];
    }
    return VK_FORMAT_UNDEFINED;
}

VkResult vr_vulkan_depth_create(VrVulkanDepth *depth, const VrVulkanDevice *device, VkExtent2D extent,
    uint32_t count, bool subsampled)
{
    if (depth->device || !device->binding.device || !count || !extent.width || !extent.height)
        return VK_ERROR_INITIALIZATION_FAILED;
    VkDevice logical = device->binding.device;
    VkPhysicalDevice physical = device->binding.physicalDevice;
    VkImageCreateFlags flags = subsampled ? VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT : 0;
    VkFormat format = depth_format(physical, flags, extent);
    if (format == VK_FORMAT_UNDEFINED) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    VrVulkanDepth pending = {.device = logical, .format = format, .count = count,
        .images = calloc(count, sizeof(*pending.images)), .views = calloc(count, sizeof(*pending.views))};
    VkResult result = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!pending.images || !pending.views) goto fail;

    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = flags, .imageType = VK_IMAGE_TYPE_2D, .format = format,
        .extent = {extent.width, extent.height, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT};
    for (uint32_t i = 0; i < count; ++i) {
        VrVulkanDepthImage *target = &pending.images[i];
        result = vkCreateImage(logical, &image, NULL, &target->image);
        if (result != VK_SUCCESS) goto fail;
        VkMemoryRequirements requirements;
        vkGetImageMemoryRequirements(logical, target->image, &requirements);
        uint32_t memory = 0;
        while (memory < properties.memoryTypeCount &&
            (!(requirements.memoryTypeBits & (1u << memory)) ||
             !(properties.memoryTypes[memory].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)))
            ++memory;
        if (memory == properties.memoryTypeCount) {
            result = VK_ERROR_FEATURE_NOT_PRESENT;
            goto fail;
        }
        VkMemoryAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = requirements.size, .memoryTypeIndex = memory};
        result = vkAllocateMemory(logical, &allocate, NULL, &target->memory);
        if (result != VK_SUCCESS) goto fail;
        result = vkBindImageMemory(logical, target->image, target->memory, 0);
        if (result != VK_SUCCESS) goto fail;
        VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = target->image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
        result = vkCreateImageView(logical, &view, NULL, &pending.views[i]);
        if (result != VK_SUCCESS) goto fail;
    }
    *depth = pending;
    return VK_SUCCESS;

fail:
    vr_vulkan_depth_destroy(&pending);
    return result;
}

void vr_vulkan_depth_destroy(VrVulkanDepth *depth)
{
    for (uint32_t i = 0; i < depth->count; ++i) {
        if (depth->views && depth->views[i]) vkDestroyImageView(depth->device, depth->views[i], NULL);
        if (depth->images && depth->images[i].image) vkDestroyImage(depth->device, depth->images[i].image, NULL);
        if (depth->images && depth->images[i].memory) vkFreeMemory(depth->device, depth->images[i].memory, NULL);
    }
    free(depth->views);
    free(depth->images);
    *depth = (VrVulkanDepth){0};
}
