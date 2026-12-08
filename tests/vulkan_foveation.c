#include "vulkan_foveation.h"

static unsigned created, destroyed, updated, invalid_eye;
static unsigned loss_on_create, loss_on_update;
static bool expect_subsampled, drop_map;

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
    *out = (XrSwapchain)(uintptr_t)++created;
    return created == loss_on_create ? XR_SESSION_LOSS_PENDING : XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEnumerateSwapchainImages(XrSwapchain handle,
    uint32_t capacity, uint32_t *count, XrSwapchainImageBaseHeader *out)
{
    if (!handle || (uintptr_t)handle > created) return XR_ERROR_HANDLE_INVALID;
    *count = 2;
    if (!capacity) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    XrSwapchainImageVulkanKHR *colors = (void *)out;
    for (unsigned i = 0; i < *count; ++i) {
        XrSwapchainImageFoveationVulkanFB *map = colors[i].next;
        if (!map || map->type != XR_TYPE_SWAPCHAIN_IMAGE_FOVEATION_VULKAN_FB)
            return XR_ERROR_VALIDATION_FAILURE;
        colors[i].image = (VkImage)(uintptr_t)(i + 1u);
        map->image = (drop_map || (uintptr_t)handle == invalid_eye) && i == 1 ? VK_NULL_HANDLE : (VkImage)(uintptr_t)(i + 3u);
        map->width = 64;
        map->height = 64;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrDestroySwapchain(XrSwapchain handle)
{
    if (!handle || (uintptr_t)handle > created) return XR_ERROR_HANDLE_INVALID;
    destroyed |= 1u << (uintptr_t)handle;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL apply(XrSwapchain handle, const XrSwapchainStateBaseHeaderFB *state)
{
    if (!handle || (uintptr_t)handle > created || state->type != XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB)
        return XR_ERROR_VALIDATION_FAILURE;
    updated |= 1u << (uintptr_t)handle;
    return (uintptr_t)handle == loss_on_update ? XR_SESSION_LOSS_PENDING : XR_SUCCESS;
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
    if (destroyed != 2 || eye.handle) return 3;

    expect_subsampled = false;
    drop_map = true;
    destroyed = updated = false;
    if (vr_vulkan_eye_create(&eye, &profile, XR_NULL_HANDLE,
            VK_FORMAT_R8G8B8A8_SRGB, 1280, 720, false) != XR_ERROR_RUNTIME_FAILURE)
        return 4;
    if (destroyed != 4 || updated || eye.handle || eye.images) return 5;

    VrVulkanEye stereo[2] = {0};
    const VkExtent2D extents[2] = {{1280, 720}, {1320, 740}};
    drop_map = false;
    invalid_eye = created + 2;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, false) != XR_ERROR_RUNTIME_FAILURE || stereo[0].handle || stereo[1].handle ||
        stereo[0].images || stereo[1].images || destroyed != 24 || updated != 8)
        return 6;

    if (XR_FAILED(vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, false)) || !stereo[0].handle || !stereo[1].handle ||
        stereo[0].handle == stereo[1].handle || stereo[1].extent.width != 1320 || updated != 104)
        return 7;
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);

    loss_on_create = created + 1;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, false) != XR_SESSION_LOSS_PENDING || created != loss_on_create ||
        destroyed != (1u << loss_on_create) || updated || stereo[0].handle || stereo[1].handle)
        return 8;

    loss_on_update = created + 2;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, false) != XR_SESSION_LOSS_PENDING || created != loss_on_update ||
        destroyed != (3u << (loss_on_update - 1)) || destroyed != updated ||
        stereo[0].handle || stereo[1].handle)
        return 9;
    return 0;
}
