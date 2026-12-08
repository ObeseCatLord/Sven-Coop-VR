#include "vulkan_foveation.h"
#include <stdlib.h>

XrResult vr_vulkan_eye_create(VrVulkanEye *eye, const VrFoveation *profile,
    XrSession session, int64_t format, VkExtent2D extent, VkExtent2D max_texel, bool subsampled)
{
    if (eye->handle || eye->images) return XR_ERROR_CALL_ORDER_INVALID;
    if (!extent.width || !extent.height || !profile->profile) return XR_ERROR_VALIDATION_FAILURE;
    if (!max_texel.width || !max_texel.height) return XR_ERROR_FEATURE_UNSUPPORTED;

    XrVulkanSwapchainCreateInfoMETA vulkan = {
        .type = XR_TYPE_VULKAN_SWAPCHAIN_CREATE_INFO_META,
        .additionalCreateFlags = VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT,
    };
    XrSwapchainCreateInfoFoveationFB foveation = {
        .type = XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB,
        .next = subsampled ? &vulkan : NULL,
        .flags = XR_SWAPCHAIN_CREATE_FOVEATION_FRAGMENT_DENSITY_MAP_BIT_FB,
    };
    XrSwapchainCreateInfo info = {.type = XR_TYPE_SWAPCHAIN_CREATE_INFO, .next = &foveation,
        .usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT,
        .format = format, .sampleCount = 1, .width = extent.width, .height = extent.height,
        .faceCount = 1, .arraySize = 1, .mipCount = 1};
    XrSwapchain handle = XR_NULL_HANDLE;
    XrResult result = xrCreateSwapchain(session, &info, &handle);
    if (XR_FAILED(result)) return result;
    eye->handle = handle;
    if (result != XR_SUCCESS) {
        vr_vulkan_eye_destroy(eye);
        return result;
    }

    XrSwapchainImageVulkanKHR *colors = NULL;
    XrSwapchainImageFoveationVulkanFB *maps = NULL;
    uint32_t count = 0;
    result = xrEnumerateSwapchainImages(eye->handle, 0, &count, NULL);
    if (result != XR_SUCCESS) goto done;
    if (!count) { result = XR_ERROR_RUNTIME_FAILURE; goto done; }
    colors = calloc(count, sizeof(*colors));
    maps = calloc(count, sizeof(*maps));
    eye->images = calloc(count, sizeof(*eye->images));
    if (!colors || !maps || !eye->images) { result = XR_ERROR_OUT_OF_MEMORY; goto done; }

    for (uint32_t i = 0; i < count; ++i) {
        maps[i].type = XR_TYPE_SWAPCHAIN_IMAGE_FOVEATION_VULKAN_FB;
        colors[i].type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
        colors[i].next = &maps[i];
    }
    uint32_t written = 0;
    result = xrEnumerateSwapchainImages(eye->handle, count, &written,
        (XrSwapchainImageBaseHeader *)colors);
    if (result != XR_SUCCESS) goto done;
    if (written != count) { result = XR_ERROR_RUNTIME_FAILURE; goto done; }
    for (uint32_t i = 0; i < count; ++i) {
        if (!colors[i].image || !maps[i].image || !maps[i].width || !maps[i].height) {
            result = XR_ERROR_RUNTIME_FAILURE;
            goto done;
        }
        VkExtent2D density = {maps[i].width, maps[i].height};
        if (!vr_vulkan_density_covers(extent, density, max_texel)) {
            result = XR_ERROR_FEATURE_UNSUPPORTED;
            goto done;
        }
        eye->images[i] = (VrVulkanEyeImage){colors[i].image, maps[i].image, density};
    }
    result = vr_foveation_apply_initial(profile, eye->handle);
    if (result == XR_SUCCESS) {
        eye->count = count;
        eye->color_format = (VkFormat)format;
        eye->extent = extent;
        eye->subsampled = subsampled;
    }

done:
    free(colors);
    free(maps);
    if (result != XR_SUCCESS) vr_vulkan_eye_destroy(eye);
    return result;
}

static XrResult create_eye_pair(VrVulkanEye eyes[2], const VrFoveation *profile,
    XrSession session, int64_t format, const VkExtent2D extents[2], VkExtent2D max_texel, bool subsampled)
{
    if (eyes[0].handle || eyes[0].images || eyes[1].handle || eyes[1].images)
        return XR_ERROR_CALL_ORDER_INVALID;
    XrResult result = vr_vulkan_eye_create(&eyes[0], profile, session, format,
        extents[0], max_texel, subsampled);
    if (result != XR_SUCCESS) return result;
    result = vr_vulkan_eye_create(&eyes[1], profile, session, format,
        extents[1], max_texel, subsampled);
    if (result != XR_SUCCESS) vr_vulkan_eye_destroy(&eyes[0]);
    return result;
}

XrResult vr_vulkan_eye_pair_create(VrVulkanEye eyes[2], const VrFoveation *profile,
    XrSession session, int64_t format, const VkExtent2D extents[2], VkExtent2D max_texel,
    bool non_subsampled, bool subsampled)
{
    if (!max_texel.width || !max_texel.height) return XR_ERROR_FEATURE_UNSUPPORTED;
    if (non_subsampled) {
        XrResult status = create_eye_pair(eyes, profile, session, format, extents, max_texel, false);
        if (!subsampled || (status != XR_ERROR_FEATURE_UNSUPPORTED &&
            status != XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED))
            return status;
    }
    if (!subsampled) return XR_ERROR_FEATURE_UNSUPPORTED;
    return create_eye_pair(eyes, profile, session, format, extents, max_texel, true);
}

XrResult vr_vulkan_foveated_pair_open(VrVulkanEye eyes[2], VrFoveation *profile,
    XrInstance instance, XrSystemId system, XrSession session, int64_t format,
    const VkExtent2D extents[2], const VrVulkanDevice *device, bool eye_tracked, XrFoveationLevelFB strength)
{
    XrResult status = vr_foveation_create(profile, instance, system, session, eye_tracked, strength);
    if (status != XR_SUCCESS) return status;
    return vr_vulkan_eye_pair_create(eyes, profile, session, format, extents, device->max_density_texel,
        device->density.fragmentDensityMapNonSubsampledImages, device->allow_subsampled);
}

XrResult vr_vulkan_retry_subsampled_pair(VrVulkanEye eyes[2], const VrFoveation *profile,
    XrSession session, const VrVulkanDevice *device, VkResult target_error)
{
    if (!device->allow_subsampled || !eyes[0].handle || !eyes[1].handle ||
        eyes[0].subsampled || eyes[1].subsampled ||
        (target_error != VK_ERROR_FORMAT_NOT_SUPPORTED && target_error != VK_ERROR_FEATURE_NOT_PRESENT))
        return XR_ERROR_FEATURE_UNSUPPORTED;
    const VkExtent2D extents[2] = {eyes[0].extent, eyes[1].extent};
    VkFormat format = eyes[0].color_format;
    vr_vulkan_eye_destroy(&eyes[0]);
    vr_vulkan_eye_destroy(&eyes[1]);
    return vr_vulkan_eye_pair_create(eyes, profile, session, format, extents,
        device->max_density_texel, false, true);
}

void vr_vulkan_eye_destroy(VrVulkanEye *eye)
{
    if (eye->handle) xrDestroySwapchain(eye->handle);
    free(eye->images);
    *eye = (VrVulkanEye){0};
}
