#ifndef SVEN_VR_FOVEATION_H
#define SVEN_VR_FOVEATION_H
#include <openxr/openxr.h>
#include <stdbool.h>

typedef struct {
    bool swapchain_update, profile, levels, vulkan_images, eye_tracked, vulkan_create_info;
} VrFoveationExtensions;

typedef struct {
    PFN_xrCreateFoveationProfileFB create_profile;
    PFN_xrDestroyFoveationProfileFB destroy_profile;
    PFN_xrUpdateSwapchainFB update_swapchain;
    PFN_xrGetFoveationEyeTrackedStateMETA get_eye_state;
    XrFoveationProfileFB profile, fixed_profile;
    bool eye_tracked;
} VrFoveation;

VrFoveationExtensions vr_foveation_extensions(const XrExtensionProperties *properties, uint32_t count);
/* Advertised extensions do not establish Vulkan device support. Only request
 * these when the backend will consume VK_EXT_fragment_density_map attachments. */
unsigned vr_foveation_request(VrFoveationExtensions caps, bool density_maps,
                              const char *extensions[6]);
XrFoveationLevelFB vr_foveation_level(const char *value);
XrResult vr_foveation_create(VrFoveation *foveation, XrInstance instance,
    XrSystemId system, XrSession session, bool request_eye_tracking, XrFoveationLevelFB strength);
XrResult vr_foveation_apply_initial(const VrFoveation *foveation, XrSwapchain swapchain);
XrResult vr_foveation_prepare_frame(const VrFoveation *foveation, XrSession session,
    const XrSwapchain eyes[2], bool *tracked);
void vr_foveation_destroy(VrFoveation *foveation);
#endif
