#include "session.h"
#include <stdint.h>

static enum { REGULAR, FOVEATED, PANEL } expected;

static XrSwapchain swapchain(unsigned index)
{
    return (XrSwapchain)(uintptr_t)index;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEndFrame(XrSession session, const XrFrameEndInfo *end)
{
    (void)session;
    if (end->layerCount != 1 || !end->layers) return XR_ERROR_VALIDATION_FAILURE;
    if (expected == PANEL) {
        if (end->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return XR_ERROR_VALIDATION_FAILURE;
        const XrCompositionLayerQuad *panel = (const void *)end->layers[0];
        return panel->subImage.swapchain == swapchain(5) ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
    }
    if (end->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) return XR_ERROR_VALIDATION_FAILURE;
    const XrCompositionLayerProjection *projection = (const void *)end->layers[0];
    if (projection->viewCount != 2) return XR_ERROR_VALIDATION_FAILURE;
    for (unsigned i = 0; i < 2; ++i) {
        const XrSwapchainSubImage *image = &projection->views[i].subImage;
        unsigned index = i + (expected == FOVEATED ? 3 : 1);
        if (image->swapchain != swapchain(index) || image->imageRect.extent.width != (int32_t)(index * 10))
            return XR_ERROR_VALIDATION_FAILURE;
    }
    return XR_SUCCESS;
}

int main(void)
{
    VrSession vr = {.begun = true, .render = true, .foveated_frame = true};
    for (unsigned i = 0; i < 2; ++i) {
        vr.eyes[i].swapchain = swapchain(i + 1);
        vr.eyes[i].width = (int)(i + 1) * 10;
        vr.foveated_eyes[i].handle = swapchain(i + 3);
        vr.foveated_eyes[i].extent.width = (i + 3) * 10;
    }
    vr.panel.swapchain = swapchain(5);
    expected = FOVEATED;
    if (!vr_end_frame(&vr, true, false) || vr.foveated_frame || vr.begun || vr.render)
        return 1;
    vr.begun = true;
    expected = REGULAR;
    if (!vr_end_frame(&vr, true, false)) return 2;
    vr.begun = true;
    expected = PANEL;
    if (!vr_end_frame(&vr, false, true)) return 3;
    return 0;
}
