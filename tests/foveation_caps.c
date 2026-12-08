#include "foveation.h"
#include <math.h>
#include <string.h>

static bool gaze_valid = true, tracked_symbols = true;
static XrVector2f gaze_centers[2];
static XrResult gaze_result = XR_SUCCESS, tracked_create_result = XR_SUCCESS;
static const char *lost_proc;
static XrFoveationLevelFB expected_level = XR_FOVEATION_LEVEL_HIGH_FB;
static unsigned activated[5], calls, destroyed, profiles_created, system_queries;

static XrResult XRAPI_CALL create_profile(XrSession session, const XrFoveationProfileCreateInfoFB *info,
    XrFoveationProfileFB *profile)
{
    (void)session;
    const XrFoveationLevelProfileCreateInfoFB *level = info->next;
    if (!level || level->level != expected_level) return XR_ERROR_VALIDATION_FAILURE;
    ++profiles_created;
    *profile = (XrFoveationProfileFB)(uintptr_t)(level->next ? 2 : 1);
    return level->next ? tracked_create_result : XR_SUCCESS;
}

static XrResult XRAPI_CALL destroy_profile(XrFoveationProfileFB profile)
{
    destroyed |= 1u << (uintptr_t)profile;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL update(XrSwapchain eye, const XrSwapchainStateBaseHeaderFB *state)
{
    const XrSwapchainStateFoveationFB *foveation = (const void *)state;
    if (calls >= 5 || state->type != XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB)
        return XR_ERROR_VALIDATION_FAILURE;
    activated[calls++] = (unsigned)(uintptr_t)foveation->profile * 10 + (unsigned)(uintptr_t)eye;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL gaze(XrSession session, XrFoveationEyeTrackedStateMETA *state)
{
    (void)session;
    if (calls != 2 || state->type != XR_TYPE_FOVEATION_EYE_TRACKED_STATE_META)
        return XR_ERROR_CALL_ORDER_INVALID;
    activated[calls++] = 0;
    if (gaze_valid) state->flags = XR_FOVEATION_EYE_TRACKED_STATE_VALID_BIT_META;
    memcpy(state->foveationCenter, gaze_centers, sizeof(gaze_centers));
    return gaze_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char *name,
    PFN_xrVoidFunction *function)
{
    (void)instance;
    if (lost_proc && !strcmp(name, lost_proc)) return XR_ERROR_INSTANCE_LOST;
    if (!strcmp(name, "xrCreateFoveationProfileFB")) *function = (PFN_xrVoidFunction)create_profile;
    else if (!strcmp(name, "xrDestroyFoveationProfileFB")) *function = (PFN_xrVoidFunction)destroy_profile;
    else if (!strcmp(name, "xrUpdateSwapchainFB")) *function = (PFN_xrVoidFunction)update;
    else if (tracked_symbols && !strcmp(name, "xrGetFoveationEyeTrackedStateMETA"))
        *function = (PFN_xrVoidFunction)gaze;
    else return XR_ERROR_FUNCTION_UNSUPPORTED;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetSystemProperties(XrInstance instance, XrSystemId system,
    XrSystemProperties *properties)
{
    (void)instance;
    (void)system;
    ++system_queries;
    XrSystemFoveationEyeTrackedPropertiesMETA *tracking = properties->next;
    if (!tracking || tracking->type != XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META)
        return XR_ERROR_VALIDATION_FAILURE;
    tracking->supportsFoveationEyeTracked = true;
    return XR_SUCCESS;
}

int main(void)
{
    if (vr_foveation_level("0") != XR_FOVEATION_LEVEL_NONE_FB ||
        vr_foveation_level("1") != XR_FOVEATION_LEVEL_LOW_FB ||
        vr_foveation_level("2") != XR_FOVEATION_LEVEL_MEDIUM_FB ||
        vr_foveation_level("3") != XR_FOVEATION_LEVEL_HIGH_FB ||
        vr_foveation_level(NULL) != XR_FOVEATION_LEVEL_MEDIUM_FB ||
        vr_foveation_level("") != XR_FOVEATION_LEVEL_MEDIUM_FB ||
        vr_foveation_level("42") != XR_FOVEATION_LEVEL_MEDIUM_FB)
        return 12;
    XrExtensionProperties advertised[] = {
        {.extensionName = XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME},
        {.extensionName = XR_FB_FOVEATION_EXTENSION_NAME},
        {.extensionName = XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME},
        {.extensionName = "XR_FB_foveation_vulkan"},
        {.extensionName = XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME},
        {.extensionName = "XR_META_vulkan_swapchain_create_info"},
    };
    const char *requested[6];
    if (vr_foveation_request(vr_foveation_extensions(advertised, 3), true, requested) != 0)
        return 1;
    VrFoveationExtensions caps = vr_foveation_extensions(advertised, 6);
    if (vr_foveation_request(caps, false, requested) != 0)
        return 2;
    if (vr_foveation_request(vr_foveation_extensions(advertised, 4), true, requested) != 4)
        return 3;
    if (vr_foveation_request(caps, true, requested) != 6 ||
        strcmp(requested[4], XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME) ||
        strcmp(requested[5], "XR_META_vulkan_swapchain_create_info"))
        return 4;

    VrFoveation foveation = {0};
    if (vr_foveation_create(&foveation, XR_NULL_HANDLE, 1, XR_NULL_HANDLE, true,
            vr_foveation_level("3")) != XR_SUCCESS ||
        !foveation.eye_tracked || (uintptr_t)foveation.profile != 2 || (uintptr_t)foveation.fixed_profile != 1)
        return 5;
    const XrSwapchain eyes[2] = {(XrSwapchain)(uintptr_t)1, (XrSwapchain)(uintptr_t)2};
    bool tracked = false;
    if (vr_foveation_prepare_frame(&foveation, XR_NULL_HANDLE, eyes, &tracked) != XR_SUCCESS ||
        !tracked || calls != 3 || activated[0] != 21 || activated[1] != 22 || activated[2] != 0)
        return 6;
    gaze_valid = false;
    calls = 0;
    if (vr_foveation_prepare_frame(&foveation, XR_NULL_HANDLE, eyes, &tracked) != XR_SUCCESS ||
        tracked || calls != 5 || activated[3] != 11 || activated[4] != 12)
        return 7;
    gaze_valid = true;
    for (unsigned eye = 0; eye < 2; ++eye) {
        gaze_centers[eye].x = eye ? NAN : 1.1f;
        calls = 0;
        if (vr_foveation_prepare_frame(&foveation, XR_NULL_HANDLE, eyes, &tracked) != XR_SUCCESS ||
            tracked || calls != 5 || activated[3] != 11 || activated[4] != 12)
            return 18;
        gaze_centers[eye].x = eye ? -1 : 1;
    }
    calls = 0;
    if (vr_foveation_prepare_frame(&foveation, XR_NULL_HANDLE, eyes, &tracked) != XR_SUCCESS ||
        !tracked || calls != 3 || activated[0] != 21 || activated[1] != 22)
        return 8;
    gaze_result = XR_SESSION_LOSS_PENDING;
    calls = 0;
    if (vr_foveation_prepare_frame(&foveation, XR_NULL_HANDLE, eyes, &tracked) != XR_SESSION_LOSS_PENDING ||
        tracked || calls != 3) return 9;
    vr_foveation_destroy(&foveation);
    if (destroyed != 6 || foveation.profile || foveation.fixed_profile) return 10;
    tracked_symbols = false;
    expected_level = XR_FOVEATION_LEVEL_LOW_FB;
    if (vr_foveation_create(&foveation, XR_NULL_HANDLE, 1, XR_NULL_HANDLE, true,
            vr_foveation_level("1")) != XR_SUCCESS ||
        foveation.eye_tracked || (uintptr_t)foveation.profile != 1) return 11;
    vr_foveation_destroy(&foveation);
    tracked_symbols = true;
    tracked_create_result = XR_SESSION_LOSS_PENDING;
    destroyed = 0;
    if (vr_foveation_create(&foveation, XR_NULL_HANDLE, 1, XR_NULL_HANDLE, true,
            vr_foveation_level("1")) != XR_SESSION_LOSS_PENDING || foveation.eye_tracked ||
        (uintptr_t)foveation.profile != 1 || destroyed != 4)
        return 13;
    vr_foveation_destroy(&foveation);
    if (destroyed != 6 || foveation.profile) return 14;

    unsigned prior_profiles = profiles_created, prior_queries = system_queries;
    lost_proc = "xrUpdateSwapchainFB";
    if (vr_foveation_create(&foveation, XR_NULL_HANDLE, 1, XR_NULL_HANDLE, true,
            XR_FOVEATION_LEVEL_LOW_FB) != XR_ERROR_INSTANCE_LOST ||
        profiles_created != prior_profiles || foveation.profile) return 15;
    lost_proc = "xrGetFoveationEyeTrackedStateMETA";
    destroyed = 0;
    if (vr_foveation_create(&foveation, XR_NULL_HANDLE, 1, XR_NULL_HANDLE, true,
            XR_FOVEATION_LEVEL_LOW_FB) != XR_ERROR_INSTANCE_LOST ||
        profiles_created != prior_profiles + 1 || system_queries != prior_queries || foveation.eye_tracked)
        return 16;
    vr_foveation_destroy(&foveation);
    if (destroyed != 2) return 17;
    return 0;
}
