#include "foveation.h"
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

XrResult vr_foveation_create(VrFoveation *foveation, XrInstance instance,
                            XrSystemId system, XrSession session, bool request_eye_tracking)
{
    if (foveation->profile) return XR_ERROR_CALL_ORDER_INVALID;
    if (XR_FAILED(xrGetInstanceProcAddr(instance, "xrCreateFoveationProfileFB",
            (PFN_xrVoidFunction *)&foveation->create_profile)) ||
        XR_FAILED(xrGetInstanceProcAddr(instance, "xrDestroyFoveationProfileFB",
            (PFN_xrVoidFunction *)&foveation->destroy_profile)) ||
        XR_FAILED(xrGetInstanceProcAddr(instance, "xrUpdateSwapchainFB",
            (PFN_xrVoidFunction *)&foveation->update_swapchain)) ||
        !foveation->create_profile || !foveation->destroy_profile || !foveation->update_swapchain)
        return XR_ERROR_FUNCTION_UNSUPPORTED;

    XrFoveationLevelProfileCreateInfoFB level = {.type = XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB,
        .level = XR_FOVEATION_LEVEL_MEDIUM_FB, .dynamic = XR_FOVEATION_DYNAMIC_DISABLED_FB};
    XrFoveationProfileCreateInfoFB create = {.type = XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB,
        .next = &level};
    XrFoveationEyeTrackedProfileCreateInfoMETA eye = {
        .type = XR_TYPE_FOVEATION_EYE_TRACKED_PROFILE_CREATE_INFO_META};
    if (request_eye_tracking) {
        XrSystemFoveationEyeTrackedPropertiesMETA supports = {
            .type = XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
        XrSystemProperties properties = {.type = XR_TYPE_SYSTEM_PROPERTIES, .next = &supports};
        if (XR_SUCCEEDED(xrGetSystemProperties(instance, system, &properties)) &&
            supports.supportsFoveationEyeTracked) {
            level.next = &eye;
            XrResult result = foveation->create_profile(session, &create, &foveation->profile);
            if (XR_SUCCEEDED(result)) { foveation->eye_tracked = true; return result; }
            level.next = NULL;
        }
    }
    return foveation->create_profile(session, &create, &foveation->profile);
}

XrResult vr_foveation_apply(const VrFoveation *foveation, XrSwapchain swapchain)
{
    if (!foveation->profile || !foveation->update_swapchain) return XR_ERROR_CALL_ORDER_INVALID;
    XrSwapchainStateFoveationFB state = {.type = XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB,
        .profile = foveation->profile};
    return foveation->update_swapchain(swapchain, (const XrSwapchainStateBaseHeaderFB *)&state);
}

void vr_foveation_destroy(VrFoveation *foveation)
{
    if (foveation->profile) foveation->destroy_profile(foveation->profile);
    memset(foveation, 0, sizeof(*foveation));
}
