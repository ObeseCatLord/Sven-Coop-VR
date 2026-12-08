#ifndef SVENVR_XR_SWAPCHAIN_H
#define SVENVR_XR_SWAPCHAIN_H
#include <stdbool.h>
#include <openxr/openxr.h>

enum { VrSwapchainWaitNs = 250000000, VrSwapchainFrameWaitNs = 2000000 };

typedef struct {
    bool pending;
    uint32_t index;
} VrXrImageWait;

static inline XrResult vr_xr_release_image(XrSwapchain swapchain)
{
    XrSwapchainImageReleaseInfo release = {.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    return xrReleaseSwapchainImage(swapchain, &release);
}

/* A timeout retains the acquired image for the next wait. Only success permits
 * drawing. After any other result the caller must retire the swapchain. */
static inline XrResult vr_xr_wait_pending_image(XrSwapchain swapchain, VrXrImageWait *image,
    XrDuration timeout, uint32_t *index)
{
    if (!image->pending) {
        XrSwapchainImageAcquireInfo acquire = {.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrResult result = xrAcquireSwapchainImage(swapchain, &acquire, &image->index);
        if (result != XR_SUCCESS) return result;
    }

    XrSwapchainImageWaitInfo wait = {.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, .timeout = timeout};
    XrResult result = xrWaitSwapchainImage(swapchain, &wait);
    image->pending = result == XR_TIMEOUT_EXPIRED;
    if (result == XR_SUCCESS) *index = image->index;
    /* The runtime transferred ownership on a pending loss, but there is nothing to draw. */
    if (result == XR_SESSION_LOSS_PENDING) vr_xr_release_image(swapchain);
    return result;
}

/* One attempt for diagnostics that destroy the swapchain on timeout. */
static inline XrResult vr_xr_wait_image(XrSwapchain swapchain, XrDuration timeout, uint32_t *index)
{
    VrXrImageWait image = {0};
    return vr_xr_wait_pending_image(swapchain, &image, timeout, index);
}

#endif
