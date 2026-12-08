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

static const VkFormat depth_formats[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM};

static XrResult choose_depth_format(XrSession session, VkFormat *format)
{
    uint32_t count = 0;
    XrResult result = xrEnumerateSwapchainFormats(session, 0, &count, NULL);
    if (result != XR_SUCCESS) return result;
    if (!count) return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    int64_t *formats = calloc(count, sizeof(*formats));
    if (!formats) return XR_ERROR_OUT_OF_MEMORY;
    uint32_t written = 0;
    result = xrEnumerateSwapchainFormats(session, count, &written, formats);
    if (result == XR_SUCCESS && written > count) result = XR_ERROR_RUNTIME_FAILURE;
    if (result == XR_SUCCESS) {
        result = XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
        for (unsigned i = 0; i < sizeof(depth_formats)/sizeof(*depth_formats) && result != XR_SUCCESS; ++i)
            for (uint32_t j = 0; j < written; ++j)
                if (formats[j] == depth_formats[i]) {
                    *format = depth_formats[i];
                    result = XR_SUCCESS;
                    break;
                }
    }
    free(formats);
    return result;
}

XrResult vr_vulkan_depth_swapchain_create(VrVulkanDepthSwapchain *depth, XrSession session,
    const VrVulkanDevice *device, const VrVulkanEye *eye, VkResult *vk)
{
    *vk = VK_SUCCESS;
    VkFormat format;
    XrResult result = choose_depth_format(session, &format);
    if (result != XR_SUCCESS) return result;
    XrVulkanSwapchainCreateInfoMETA subsampled = {.type = XR_TYPE_VULKAN_SWAPCHAIN_CREATE_INFO_META,
        .additionalCreateFlags = VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT};
    if (eye->subsampled && !device->allow_subsampled) return XR_ERROR_FEATURE_UNSUPPORTED;
    XrSwapchainCreateInfo create = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO,
        .next = eye->subsampled ? &subsampled : NULL,
        .usageFlags = XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT,
        .format = format, .sampleCount = 1, .width = eye->extent.width, .height = eye->extent.height,
        .faceCount = 1, .arraySize = 1, .mipCount = 1};
    XrSwapchain handle = XR_NULL_HANDLE;
    result = xrCreateSwapchain(session, &create, &handle);
    if (XR_FAILED(result)) return result;
    depth->handle = handle;
    depth->device = device->binding.device;
    depth->format = format;
    if (result != XR_SUCCESS) goto fail;
    result = xrEnumerateSwapchainImages(handle, 0, &depth->count, NULL);
    if (result != XR_SUCCESS) goto fail;
    if (!depth->count) {
        result = XR_ERROR_RUNTIME_FAILURE;
        goto fail;
    }
    XrSwapchainImageVulkan2KHR *images = calloc(depth->count, sizeof(*images));
    depth->views = calloc(depth->count, sizeof(*depth->views));
    if (!images || !depth->views) {
        free(images);
        result = XR_ERROR_OUT_OF_MEMORY;
        goto fail;
    }
    for (uint32_t i = 0; i < depth->count; ++i) images[i].type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR;
    uint32_t written = 0;
    result = xrEnumerateSwapchainImages(handle, depth->count, &written, (XrSwapchainImageBaseHeader *)images);
    if (result == XR_SUCCESS && written != depth->count) result = XR_ERROR_RUNTIME_FAILURE;
    for (uint32_t i = 0; result == XR_SUCCESS && i < written; ++i) {
        if (!images[i].image) {
            result = XR_ERROR_RUNTIME_FAILURE;
            break;
        }
        VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = images[i].image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
        VkImageView created;
        *vk = vkCreateImageView(depth->device, &view, NULL, &created);
        if (*vk == VK_SUCCESS) depth->views[i] = created;
        else result = XR_ERROR_RUNTIME_FAILURE;
    }
    free(images);
    if (result == XR_SUCCESS) return result;
fail:
    vr_vulkan_depth_swapchain_destroy(depth);
    return result;
}

void vr_vulkan_depth_swapchain_destroy(VrVulkanDepthSwapchain *depth)
{
    if (depth->views) {
        for (uint32_t i = 0; i < depth->count; ++i)
            if (depth->views[i]) vkDestroyImageView(depth->device, depth->views[i], NULL);
        free(depth->views);
    }
    if (depth->handle) xrDestroySwapchain(depth->handle);
    *depth = (VrVulkanDepthSwapchain){0};
}

VkResult vr_vulkan_render_targets_with_depth(VrVulkanEyeTargets *targets, const VrVulkanDevice *device,
    const VrVulkanEye *eye, bool density, const VrVulkanDepthSwapchain *depth)
{
    const VrVulkanEyeTargetInfo info = {
        .density_features = device->density, .max_density_texel = device->max_density_texel,
        .density_format = density ? VR_VULKAN_DENSITY_FORMAT : VK_FORMAT_UNDEFINED,
        .density_layout = VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT,
        .samples = VK_SAMPLE_COUNT_1_BIT, .depth_format = depth->format,
        .depth_views = depth->views, .depth_count = depth->count,
    };
    return vr_vulkan_eye_targets_create(targets, device->binding.device, eye, &info);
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
    const uint32_t unavailable = properties.memoryTypeCount;
    uint32_t lazy = unavailable, regular = unavailable;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (1u << i))) continue;
        VkMemoryPropertyFlags flags = properties.memoryTypes[i].propertyFlags;
        if (!(flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) || (flags & VK_MEMORY_PROPERTY_PROTECTED_BIT))
            continue;
        if (flags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) {
            if (lazy == unavailable && (image->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT))
                lazy = i;
        } else if (regular == unavailable) regular = i;
    }
    if (lazy == unavailable && regular == unavailable) {
        result = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    VkMemoryAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = lazy != unavailable ? lazy : regular};
    VkDeviceMemory memory;
    result = vkAllocateMemory(logical, &allocate, NULL, &memory);
    if (result == VK_ERROR_OUT_OF_DEVICE_MEMORY && lazy != unavailable && regular != unavailable) {
        /* A compatible device-local heap can still back a transient attachment. */
        allocate.memoryTypeIndex = regular;
        result = vkAllocateMemory(logical, &allocate, NULL, &memory);
    }
    if (result != VK_SUCCESS) goto fail;
    pending.memory = memory;
    result = vkBindImageMemory(logical, pending.image, pending.memory, 0);
    if (result != VK_SUCCESS) goto fail;
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = pending.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = image->format,
        .subresourceRange = {aspect, 0, 1, 0, 1}};
    VkImageView handle;
    result = vkCreateImageView(logical, &view, NULL, &handle);
    if (result != VK_SUCCESS) goto fail;
    pending.view = handle;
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

static VkResult make_depth(VrVulkanAttachment *depth, VkFormat *format, const VrVulkanDevice *device,
    VkExtent2D extent, bool subsampled, VkSampleCountFlagBits samples)
{
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = subsampled ? VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT : 0, .imageType = VK_IMAGE_TYPE_2D,
        .extent = {extent.width, extent.height, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = samples, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT};
    for (unsigned i = 0; i < sizeof(depth_formats)/sizeof(*depth_formats); ++i) {
        image.format = depth_formats[i];
        image.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
        if (!supports_attachment(device->binding.physicalDevice, &image)) {
            image.usage &= ~VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
            if (!supports_attachment(device->binding.physicalDevice, &image)) continue;
        }
        *format = image.format;
        return make_attachment(depth, device, &image, VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    return VK_ERROR_FORMAT_NOT_SUPPORTED;
}

VkResult vr_vulkan_render_targets_create(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned,
    const VrVulkanDevice *device, const VrVulkanEye *eye, bool density, VkSampleCountFlagBits samples)
{
    if (owned->device || !device->binding.device || !eye->count ||
        !eye->extent.width || !eye->extent.height) return VK_ERROR_INITIALIZATION_FAILED;
    bool msaa = samples > VK_SAMPLE_COUNT_1_BIT;
    if (msaa) {
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(device->binding.physicalDevice, &properties);
        if (!(properties.limits.framebufferColorSampleCounts &
            properties.limits.framebufferDepthSampleCounts & samples))
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    /* Each eye/scope waits on its own submission fence before recording the next pass. */
    VkFormat depth_format;
    VkResult result = make_depth(&owned->depth, &depth_format, device, eye->extent, eye->subsampled, samples);
    if (result != VK_SUCCESS) return result;
    owned->device = device->binding.device;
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
            .depth_format = depth_format, .depth_view = owned->depth.view,
        };
        result = vr_vulkan_eye_targets_create(targets, device->binding.device, eye, &info);
    }
    if (result != VK_SUCCESS) vr_vulkan_render_targets_destroy(targets, owned);
    return result;
}

void vr_vulkan_render_targets_destroy(VrVulkanEyeTargets *targets, VrVulkanAttachments *owned)
{
    vr_vulkan_eye_targets_destroy(targets);
    destroy_attachment(owned->device, &owned->color);
    destroy_attachment(owned->device, &owned->depth);
    *owned = (VrVulkanAttachments){0};
}
