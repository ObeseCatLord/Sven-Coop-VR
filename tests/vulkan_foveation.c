#include "vulkan_foveation.h"

static const XrSwapchain swapchain = (XrSwapchain)1;
static bool expect_subsampled, drop_map, destroyed, updated;

XRAPI_ATTR XrResult XRAPI_CALL xrCreateSwapchain(XrSession session,
    const XrSwapchainCreateInfo *info, XrSwapchain *out)
{
    (void)session;
    const XrSwapchainCreateInfoFoveationFB *create = info->next;
    if (!create || create->type != XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB ||
        !(create->flags & XR_SWAPCHAIN_CREATE_FOVEATION_FRAGMENT_DENSITY_MAP_BIT_FB))
        return XR_ERROR_VALIDATION_FAILURE;
    const XrVulkanSwapchainCreateInfoMETA *meta = create->next;
    if (expect_subsampled != (meta != NULL)) return XR_ERROR_VALIDATION_FAILURE;
    if (meta && !(meta->additionalCreateFlags & VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT))
        return XR_ERROR_VALIDATION_FAILURE;
    *out = swapchain;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEnumerateSwapchainImages(XrSwapchain handle,
    uint32_t capacity, uint32_t *count, XrSwapchainImageBaseHeader *out)
{
    if (handle != swapchain) return XR_ERROR_HANDLE_INVALID;
    *count = 2;
    if (!capacity) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    XrSwapchainImageVulkanKHR *colors = (void *)out;
    for (unsigned i = 0; i < *count; ++i) {
        XrSwapchainImageFoveationVulkanFB *map = colors[i].next;
        if (!map || map->type != XR_TYPE_SWAPCHAIN_IMAGE_FOVEATION_VULKAN_FB)
            return XR_ERROR_VALIDATION_FAILURE;
        colors[i].image = (VkImage)(uintptr_t)(i + 1u);
        map->image = drop_map && i == 1 ? VK_NULL_HANDLE : (VkImage)(uintptr_t)(i + 3u);
        map->width = 64;
        map->height = 64;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrDestroySwapchain(XrSwapchain handle)
{
    if (handle != swapchain) return XR_ERROR_HANDLE_INVALID;
    destroyed = true;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL apply(XrSwapchain handle, const XrSwapchainStateBaseHeaderFB *state)
{
    if (handle != swapchain || state->type != XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB)
        return XR_ERROR_VALIDATION_FAILURE;
    updated = true;
    return XR_SUCCESS;
}

int main(void)
{
    VrFoveation profile = {.profile = (XrFoveationProfileFB)1, .update_swapchain = apply};
    VrVulkanEye eye = {0};
    expect_subsampled = true;
    if (XR_FAILED(vr_vulkan_eye_create(&eye, &profile, XR_NULL_HANDLE,
            VK_FORMAT_R8G8B8A8_SRGB, 1280, 720, true)))
        return 1;
    if (eye.count != 2 || eye.images[1].density != (VkImage)4 ||
        eye.images[1].density_extent.width != 64 || !updated)
        return 2;
    vr_vulkan_eye_destroy(&eye);
    if (!destroyed || eye.handle) return 3;

    expect_subsampled = false;
    drop_map = true;
    destroyed = updated = false;
    if (vr_vulkan_eye_create(&eye, &profile, XR_NULL_HANDLE,
            VK_FORMAT_R8G8B8A8_SRGB, 1280, 720, false) != XR_ERROR_RUNTIME_FAILURE)
        return 4;
    return destroyed && !updated && !eye.handle && !eye.images ? 0 : 5;
}
