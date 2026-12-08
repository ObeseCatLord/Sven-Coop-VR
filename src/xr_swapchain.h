#ifndef SVENVR_XR_SWAPCHAIN_H
#define SVENVR_XR_SWAPCHAIN_H
#include <openxr/openxr.h>

enum { VrSwapchainWaitNs = 250000000 };

static inline XrResult vr_xr_release_image(XrSwapchain swapchain)
{
    XrSwapchainImageReleaseInfo release = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    return xrReleaseSwapchainImage(swapchain, &release);
}

/* Only XR_SUCCESS permits rendering. On any other result the caller must stop
 * using this swapchain and tear it down after outstanding GPU work completes. */
static inline XrResult vr_xr_wait_image(XrSwapchain swapchain, XrDuration timeout, uint32_t *index)
{
    XrSwapchainImageAcquireInfo acquire = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrResult result = xrAcquireSwapchainImage(swapchain, &acquire, index);
    if (result != XR_SUCCESS) return result;

    XrSwapchainImageWaitInfo wait = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = timeout};
    result = xrWaitSwapchainImage(swapchain, &wait);
    /* The runtime transferred ownership on a pending loss, but there is nothing to draw. */
    if (result == XR_SESSION_LOSS_PENDING) vr_xr_release_image(swapchain);
    return result;
}

#endif
