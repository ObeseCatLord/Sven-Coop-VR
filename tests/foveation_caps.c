#include "foveation.h"
#include <string.h>

int main(void)
{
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
    return 0;
}
