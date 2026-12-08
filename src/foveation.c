#include "foveation.h"
#include "xr_proc.h"
#include <string.h>

static const char vulkan_extension[] = "XR_FB_foveation_vulkan";
static const char vulkan_create_info[] = "XR_META_vulkan_swapchain_create_info";

VrFoveationExtensions vr_foveation_extensions(const XrExtensionProperties *properties, uint32_t count)
{
    VrFoveationExtensions caps = {0};
    for (uint32_t i = 0; i < count; ++i) {
        const char *extension = properties[i].extensionName;
        if (!strcmp(extension, XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME)) caps.swapchain_update = true;
        if (!strcmp(extension, XR_FB_FOVEATION_EXTENSION_NAME)) caps.profile = true;
        if (!strcmp(extension, XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME)) caps.levels = true;
        if (!strcmp(extension, vulkan_extension)) caps.vulkan_images = true;
        if (!strcmp(extension, vulkan_create_info)) caps.vulkan_create_info = true;
        if (!strcmp(extension, XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME)) caps.eye_tracked = true;
    }
    return caps;
}

unsigned vr_foveation_request(VrFoveationExtensions caps, bool density_maps,
                              const char *extensions[6])
{
    if (!density_maps || !caps.swapchain_update || !caps.profile || !caps.levels || !caps.vulkan_images)
        return 0;
    extensions[0] = XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME;
    extensions[1] = XR_FB_FOVEATION_EXTENSION_NAME;
    extensions[2] = XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME;
    extensions[3] = vulkan_extension;
    unsigned count = 4;
    if (caps.eye_tracked) extensions[count++] = XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME;
    if (caps.vulkan_create_info) extensions[count++] = vulkan_create_info;
    return count;
}

XrFoveationLevelFB vr_foveation_level(const char *value)
{
    switch (value && *value && !value[1] ? *value : '\0') {
    case '0': return XR_FOVEATION_LEVEL_NONE_FB;
    case '1': return XR_FOVEATION_LEVEL_LOW_FB;
    case '3': return XR_FOVEATION_LEVEL_HIGH_FB;
    default: return XR_FOVEATION_LEVEL_MEDIUM_FB;
    }
}

static bool session_lost(XrResult result)
{
    return result == XR_SESSION_LOSS_PENDING || result == XR_ERROR_SESSION_LOST ||
        result == XR_ERROR_INSTANCE_LOST;
}

XrResult vr_foveation_create(VrFoveation *foveation, XrInstance instance,
    XrSystemId system, XrSession session, bool request_eye_tracking, XrFoveationLevelFB strength)
{
    if (foveation->profile) return XR_ERROR_CALL_ORDER_INVALID;
    XrResult result = vr_xr_get_proc(instance, "xrCreateFoveationProfileFB",
        (PFN_xrVoidFunction *)&foveation->create_profile);
    if (result != XR_SUCCESS) return result;
    result = vr_xr_get_proc(instance, "xrDestroyFoveationProfileFB",
        (PFN_xrVoidFunction *)&foveation->destroy_profile);
    if (result != XR_SUCCESS) return result;
    result = vr_xr_get_proc(instance, "xrUpdateSwapchainFB",
        (PFN_xrVoidFunction *)&foveation->update_swapchain);
    if (result != XR_SUCCESS) return result;

    XrFoveationLevelProfileCreateInfoFB level = {.type = XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB,
        .level = strength, .dynamic = XR_FOVEATION_DYNAMIC_DISABLED_FB};
    XrFoveationProfileCreateInfoFB create = {.type = XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB,
        .next = &level};
    result = foveation->create_profile(session, &create, &foveation->profile);
    if (result != XR_SUCCESS || !request_eye_tracking) return result;
    result = vr_xr_get_proc(instance, "xrGetFoveationEyeTrackedStateMETA",
        (PFN_xrVoidFunction *)&foveation->get_eye_state);
    if (session_lost(result)) return result;
    if (result == XR_SUCCESS) {
        XrSystemFoveationEyeTrackedPropertiesMETA supports = {
            .type = XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
        XrSystemProperties properties = {.type = XR_TYPE_SYSTEM_PROPERTIES, .next = &supports};
        result = xrGetSystemProperties(instance, system, &properties);
        if (session_lost(result)) return result;
        if (result == XR_SUCCESS && supports.supportsFoveationEyeTracked) {
            XrFoveationEyeTrackedProfileCreateInfoMETA eye = {
                .type = XR_TYPE_FOVEATION_EYE_TRACKED_PROFILE_CREATE_INFO_META};
            level.next = &eye;
            XrFoveationProfileFB dynamic = XR_NULL_HANDLE;
            result = foveation->create_profile(session, &create, &dynamic);
            if (result == XR_SUCCESS) {
                foveation->fixed_profile = foveation->profile;
                foveation->profile = dynamic;
                foveation->eye_tracked = true;
                return result;
            }
            if (session_lost(result)) {
                if (result == XR_SESSION_LOSS_PENDING && dynamic)
                    foveation->destroy_profile(dynamic);
                return result;
            }
        }
    }
    return XR_SUCCESS;
}

static XrResult apply(const VrFoveation *foveation, XrSwapchain swapchain, XrFoveationProfileFB profile)
{
    if (!profile || !foveation->update_swapchain) return XR_ERROR_CALL_ORDER_INVALID;
    XrSwapchainStateFoveationFB state = {.type = XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB,
        .profile = profile};
    return foveation->update_swapchain(swapchain, (const XrSwapchainStateBaseHeaderFB *)&state);
}

XrResult vr_foveation_apply_initial(const VrFoveation *foveation, XrSwapchain swapchain)
{
    /* Swapchains can be created before the session is ready to supply gaze. */
    XrFoveationProfileFB fixed = foveation->eye_tracked ? foveation->fixed_profile : foveation->profile;
    return apply(foveation, swapchain, fixed);
}

static bool valid_eye_centers(const XrFoveationEyeTrackedStateMETA *state)
{
    if (!(state->flags & XR_FOVEATION_EYE_TRACKED_STATE_VALID_BIT_META)) return false;
    for (unsigned eye = 0; eye < 2; ++eye) {
        XrVector2f center = state->foveationCenter[eye];
        if (!(center.x >= -1 && center.x <= 1 && center.y >= -1 && center.y <= 1)) return false;
    }
    return true;
}

XrResult vr_foveation_prepare_frame(const VrFoveation *foveation, XrSession session,
    const XrSwapchain eyes[2], bool *tracked)
{
    *tracked = false;
    if (!foveation->eye_tracked) return XR_SUCCESS;
    XrResult result = apply(foveation, eyes[0], foveation->profile);
    if (result == XR_SUCCESS) result = apply(foveation, eyes[1], foveation->profile);
    if (result == XR_SUCCESS) {
        XrFoveationEyeTrackedStateMETA state = {.type = XR_TYPE_FOVEATION_EYE_TRACKED_STATE_META};
        result = foveation->get_eye_state(session, &state);
        if (result == XR_SUCCESS && valid_eye_centers(&state)) {
            *tracked = true;
            return XR_SUCCESS;
        }
    }
    if (session_lost(result)) return result;
    result = apply(foveation, eyes[0], foveation->fixed_profile);
    if (result == XR_SUCCESS) result = apply(foveation, eyes[1], foveation->fixed_profile);
    return result;
}

void vr_foveation_destroy(VrFoveation *foveation)
{
    if (foveation->profile) foveation->destroy_profile(foveation->profile);
    if (foveation->fixed_profile) foveation->destroy_profile(foveation->fixed_profile);
    memset(foveation, 0, sizeof(*foveation));
}
