#include "xr_swapchain.h"

static const XrSwapchain eye = (XrSwapchain)(uintptr_t)1;
static XrResult acquire_result = XR_SUCCESS, wait_result = XR_SUCCESS, release_result = XR_SUCCESS;
static unsigned acquires, waits, releases;

XRAPI_ATTR XrResult XRAPI_CALL xrAcquireSwapchainImage(XrSwapchain swapchain,
    const XrSwapchainImageAcquireInfo *info, uint32_t *index)
{
    if (swapchain != eye || info->type != XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO)
        return XR_ERROR_VALIDATION_FAILURE;
    ++acquires;
    *index = 3;
    return acquire_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrWaitSwapchainImage(XrSwapchain swapchain,
    const XrSwapchainImageWaitInfo *info)
{
    if (swapchain != eye || info->type != XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO ||
        info->timeout != VrSwapchainWaitNs)
        return XR_ERROR_VALIDATION_FAILURE;
    ++waits;
    return wait_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrReleaseSwapchainImage(XrSwapchain swapchain,
    const XrSwapchainImageReleaseInfo *info)
{
    if (swapchain != eye || info->type != XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO)
        return XR_ERROR_VALIDATION_FAILURE;
    ++releases;
    return release_result;
}

int main(void)
{
    uint32_t index = 0;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_SUCCESS ||
        index != 3 || acquires != 1 || waits != 1 || releases)
        return 1;
    if (vr_xr_release_image(eye) != XR_SUCCESS || releases != 1) return 2;

    wait_result = XR_TIMEOUT_EXPIRED;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_TIMEOUT_EXPIRED ||
        waits != 2 || releases != 1)
        return 3;

    wait_result = XR_SESSION_LOSS_PENDING;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_SESSION_LOSS_PENDING ||
        waits != 3 || releases != 2)
        return 4;

    acquire_result = XR_SESSION_LOSS_PENDING;
    wait_result = XR_SUCCESS;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_SESSION_LOSS_PENDING ||
        acquires != 4 || waits != 3 || releases != 2)
        return 5;

    acquire_result = XR_ERROR_SESSION_LOST;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_ERROR_SESSION_LOST ||
        waits != 3 || releases != 2)
        return 6;

    acquire_result = XR_SUCCESS;
    wait_result = XR_ERROR_SESSION_LOST;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_ERROR_SESSION_LOST ||
        waits != 4 || releases != 2)
        return 7;

    wait_result = XR_SUCCESS;
    if (vr_xr_wait_image(eye, VrSwapchainWaitNs, &index) != XR_SUCCESS) return 8;
    release_result = XR_SESSION_LOSS_PENDING;
    if (vr_xr_release_image(eye) != XR_SESSION_LOSS_PENDING || releases != 3) return 9;
    VrXrImageWait image = {0};
    acquire_result = XR_SUCCESS;
    wait_result = XR_TIMEOUT_EXPIRED;
    release_result = XR_SUCCESS;
    acquires = waits = releases = 0;
    index = 0;
    if (vr_xr_wait_pending_image(eye, &image, VrSwapchainWaitNs, &index) != XR_TIMEOUT_EXPIRED ||
        !image.pending || index || acquires != 1 || waits != 1 || releases)
        return 10;
    if (vr_xr_wait_pending_image(eye, &image, VrSwapchainWaitNs, &index) != XR_TIMEOUT_EXPIRED ||
        !image.pending || index || acquires != 1 || waits != 2 || releases)
        return 11;
    wait_result = XR_SUCCESS;
    if (vr_xr_wait_pending_image(eye, &image, VrSwapchainWaitNs, &index) != XR_SUCCESS ||
        image.pending || index != 3 || acquires != 1 || waits != 3 || releases)
        return 12;
    if (vr_xr_release_image(eye) != XR_SUCCESS || releases != 1) return 13;
    if (vr_xr_wait_pending_image(eye, &image, VrSwapchainWaitNs, &index) != XR_SUCCESS ||
        acquires != 2 || waits != 4 || releases != 1)
        return 14;
    if (vr_xr_release_image(eye) != XR_SUCCESS || releases != 2) return 15;
    return 0;
}
