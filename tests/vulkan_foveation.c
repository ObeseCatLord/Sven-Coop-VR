#include "vulkan_foveation.h"

static unsigned created, destroyed, updated, invalid_eye;
static const VkExtent2D max_texel = {32, 16};
static unsigned loss_on_create, loss_on_update;
static bool expect_subsampled, drop_map, gaze_ready;
static bool reject_right_layout;
static bool short_right_layout, short_subsampled;
static unsigned short_eye;
static unsigned non_subsampled_requests, subsampled_requests;
static unsigned tracked_updates, gaze_queries;
static XrSwapchain blocked_tracking_eye;
static XrFoveationProfileFB applied[32];

XRAPI_ATTR XrResult XRAPI_CALL xrCreateSwapchain(XrSession session,
    const XrSwapchainCreateInfo *info, XrSwapchain *out)
{
    (void)session;
    const XrSwapchainCreateInfoFoveationFB *create = info->next;
    if (!create || create->type != XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB ||
        !(create->flags & XR_SWAPCHAIN_CREATE_FOVEATION_FRAGMENT_DENSITY_MAP_BIT_FB))
        return XR_ERROR_VALIDATION_FAILURE;
    const XrVulkanSwapchainCreateInfoMETA *meta = create->next;
    if (meta) ++subsampled_requests;
    else ++non_subsampled_requests;
    if (!reject_right_layout && !short_right_layout && expect_subsampled != (meta != NULL))
        return XR_ERROR_VALIDATION_FAILURE;
    if (reject_right_layout && !meta && info->width == 1320)
        return XR_ERROR_FEATURE_UNSUPPORTED;
    if (meta && !(meta->additionalCreateFlags & VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT))
        return XR_ERROR_VALIDATION_FAILURE;
    *out = (XrSwapchain)(uintptr_t)++created;
    if (short_right_layout && (!meta || short_subsampled) && info->width == 1320)
        short_eye = created;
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
        /* 740 framebuffer rows need 47 texels. Leave the partial last row uncovered. */
        map->height = (uintptr_t)handle == short_eye && i == 1 ? 46 : 64;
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
    const XrSwapchainStateFoveationFB *profile = (const void *)state;
    if ((uintptr_t)profile->profile == 2) {
        ++tracked_updates;
        if (!gaze_ready || handle == blocked_tracking_eye) return XR_ERROR_FEATURE_UNSUPPORTED;
    }
    applied[(uintptr_t)handle] = profile->profile;
    updated |= 1u << (uintptr_t)handle;
    return (uintptr_t)handle == loss_on_update ? XR_SESSION_LOSS_PENDING : XR_SUCCESS;
}

static XrResult XRAPI_CALL gaze(XrSession session, XrFoveationEyeTrackedStateMETA *state)
{
    (void)session;
    ++gaze_queries;
    if (gaze_ready) state->flags = XR_FOVEATION_EYE_TRACKED_STATE_VALID_BIT_META;
    return XR_SUCCESS;
}

static bool check_deferred_tracking(const VkExtent2D extents[2])
{
    VrFoveation profile = {.profile = (XrFoveationProfileFB)2, .fixed_profile = (XrFoveationProfileFB)1,
        .eye_tracked = true, .update_swapchain = apply, .get_eye_state = gaze};
    VrVulkanEye stereo[2] = {0};
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, false) != XR_SUCCESS)
        return false;

    XrSwapchain eyes[2] = {stereo[0].handle, stereo[1].handle};
    uintptr_t left = (uintptr_t)eyes[0], right = (uintptr_t)eyes[1];
    bool tracked = true;
    bool fixed_at_creation = !tracked_updates && !gaze_queries &&
        applied[left] == profile.fixed_profile && applied[right] == profile.fixed_profile;
    bool fixed_without_gaze = vr_foveation_prepare_frame(&profile, XR_NULL_HANDLE, eyes, &tracked) == XR_SUCCESS &&
        !tracked && !gaze_queries && applied[left] == profile.fixed_profile && applied[right] == profile.fixed_profile;

    gaze_ready = true;
    blocked_tracking_eye = eyes[1];
    bool fixed_for_both = vr_foveation_prepare_frame(&profile, XR_NULL_HANDLE, eyes, &tracked) == XR_SUCCESS &&
        !tracked && !gaze_queries && applied[left] == profile.fixed_profile && applied[right] == profile.fixed_profile;
    blocked_tracking_eye = XR_NULL_HANDLE;
    bool tracked_in_frame = vr_foveation_prepare_frame(&profile, XR_NULL_HANDLE, eyes, &tracked) == XR_SUCCESS &&
        tracked && gaze_queries == 1 && applied[left] == profile.profile && applied[right] == profile.profile;
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);
    return fixed_at_creation && fixed_without_gaze && fixed_for_both && tracked_in_frame;
}

static bool check_target_layout_retry(const VkExtent2D extents[2], bool lose_session)
{
    VrFoveation profile = {.profile = (XrFoveationProfileFB)2, .fixed_profile = (XrFoveationProfileFB)1,
        .eye_tracked = true, .update_swapchain = apply, .get_eye_state = gaze};
    VrVulkanDevice device = {.allow_subsampled = false, .max_density_texel = max_texel};
    VrVulkanEye stereo[2] = {0};
    created = destroyed = non_subsampled_requests = subsampled_requests = 0;
    expect_subsampled = short_right_layout = false;
    invalid_eye = loss_on_create = loss_on_update = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, false) != XR_SUCCESS)
        return false;
    bool disabled = vr_vulkan_retry_subsampled_pair(stereo, &profile, XR_NULL_HANDLE,
        &device, VK_ERROR_FORMAT_NOT_SUPPORTED) == XR_ERROR_FEATURE_UNSUPPORTED;
    device.allow_subsampled = true;
    bool device_lost = vr_vulkan_retry_subsampled_pair(stereo, &profile, XR_NULL_HANDLE,
        &device, VK_ERROR_DEVICE_LOST) == XR_ERROR_FEATURE_UNSUPPORTED;
    bool unchanged = !destroyed && !subsampled_requests && created == 2 &&
        (uintptr_t)stereo[0].handle == 1 && (uintptr_t)stereo[1].handle == 2;

    expect_subsampled = true;
    if (lose_session) loss_on_update = 4;
    XrResult status = vr_vulkan_retry_subsampled_pair(stereo, &profile, XR_NULL_HANDLE,
        &device, VK_ERROR_FORMAT_NOT_SUPPORTED);
    bool transitioned;
    if (lose_session) {
        transitioned = status == XR_SESSION_LOSS_PENDING && destroyed == 30 &&
            !stereo[0].handle && !stereo[1].handle && !stereo[0].images && !stereo[1].images;
    } else {
        transitioned = status == XR_SUCCESS && destroyed == 6 &&
            stereo[0].subsampled && stereo[1].subsampled &&
            stereo[0].extent.width == extents[0].width && stereo[1].extent.height == extents[1].height &&
            stereo[1].color_format == VK_FORMAT_R8G8B8A8_SRGB &&
            applied[3] == profile.fixed_profile && applied[4] == profile.fixed_profile &&
            vr_vulkan_retry_subsampled_pair(stereo, &profile, XR_NULL_HANDLE,
                &device, VK_ERROR_FEATURE_NOT_PRESENT) == XR_ERROR_FEATURE_UNSUPPORTED && destroyed == 6;
    }
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);
    return disabled && device_lost && unchanged && transitioned && subsampled_requests == 2 && created == 4;
}

int main(void)
{
    VrFoveation profile = {.profile = (XrFoveationProfileFB)1, .update_swapchain = apply};
    VrVulkanEye eye = {0};
    expect_subsampled = true;
    if (XR_FAILED(vr_vulkan_eye_create(&eye, &profile, XR_NULL_HANDLE,
            VK_FORMAT_R8G8B8A8_SRGB, (VkExtent2D){1280, 720}, max_texel, true)))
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
            VK_FORMAT_R8G8B8A8_SRGB, (VkExtent2D){1280, 720}, max_texel, false) != XR_ERROR_RUNTIME_FAILURE)
        return 4;
    if (destroyed != 4 || updated || eye.handle || eye.images) return 5;

    VrVulkanEye stereo[2] = {0};
    const VkExtent2D extents[2] = {{1280, 720}, {1320, 740}};
    drop_map = false;
    invalid_eye = created + 2;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_ERROR_RUNTIME_FAILURE || stereo[0].handle || stereo[1].handle ||
        stereo[0].images || stereo[1].images || destroyed != 24 || updated != 8)
        return 6;

    if (XR_FAILED(vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true)) || !stereo[0].handle || !stereo[1].handle ||
        stereo[0].handle == stereo[1].handle || stereo[1].extent.width != 1320 || updated != 104)
        return 7;
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);

    loss_on_create = created + 1;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_SESSION_LOSS_PENDING || created != loss_on_create ||
        destroyed != (1u << loss_on_create) || updated || stereo[0].handle || stereo[1].handle)
        return 8;

    loss_on_update = created + 2;
    destroyed = updated = 0;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_SESSION_LOSS_PENDING || created != loss_on_update ||
        destroyed != (3u << (loss_on_update - 1)) || destroyed != updated ||
        stereo[0].handle || stereo[1].handle)
        return 9;
    if (!check_deferred_tracking(extents)) return 10;

    reject_right_layout = true;
    non_subsampled_requests = subsampled_requests = destroyed = 0;
    unsigned first = created + 1;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_SUCCESS || !stereo[0].subsampled || !stereo[1].subsampled ||
        destroyed != (1u << first) || non_subsampled_requests != 2 || subsampled_requests != 2)
        return 11;
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);

    non_subsampled_requests = subsampled_requests = destroyed = 0;
    first = created + 1;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, false) != XR_ERROR_FEATURE_UNSUPPORTED || stereo[0].handle || stereo[1].handle ||
        destroyed != (1u << first) || non_subsampled_requests != 2 || subsampled_requests)
        return 12;

    reject_right_layout = false;
    short_right_layout = true;
    non_subsampled_requests = subsampled_requests = destroyed = updated = 0;
    first = created + 1;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_SUCCESS || !stereo[0].subsampled || !stereo[1].subsampled ||
        destroyed != (3u << first) || non_subsampled_requests != 2 || subsampled_requests != 2 ||
        (updated & (1u << (first + 1))))
        return 13;
    vr_vulkan_eye_destroy(&stereo[0]);
    vr_vulkan_eye_destroy(&stereo[1]);

    short_subsampled = true;
    non_subsampled_requests = subsampled_requests = destroyed = updated = 0;
    first = created + 1;
    if (vr_vulkan_eye_pair_create(stereo, &profile, XR_NULL_HANDLE, VK_FORMAT_R8G8B8A8_SRGB,
        extents, max_texel, true, true) != XR_ERROR_FEATURE_UNSUPPORTED ||
        stereo[0].handle || stereo[1].handle || stereo[0].images || stereo[1].images ||
        destroyed != (15u << first) || updated != (5u << first))
        return 14;
    if (!check_target_layout_retry(extents, false)) return 15;
    if (!check_target_layout_retry(extents, true)) return 16;
    return 0;
}
