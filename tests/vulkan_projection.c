#include "session.h"
#include "scope_view.h"
#include <stdint.h>

static enum { REGULAR, FOVEATED, PANEL, SCOPED, FOVEATED_SCOPED, WITH_HUD, FOVEATED_ALL } expected;

static XrSwapchain swapchain(unsigned index)
{
    return (XrSwapchain)(uintptr_t)index;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEndFrame(XrSession session, const XrFrameEndInfo *end)
{
    (void)session;
    bool scoped = expected == SCOPED || expected == FOVEATED_SCOPED || expected == FOVEATED_ALL;
    bool foveated = expected == FOVEATED || expected == FOVEATED_SCOPED || expected == FOVEATED_ALL;
    bool with_hud = expected == WITH_HUD || expected == FOVEATED_ALL;
    if (end->layerCount != 1u + scoped + with_hud || !end->layers) return XR_ERROR_VALIDATION_FAILURE;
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
        unsigned index = i + (foveated ? 3 : 1);
        if (image->swapchain != swapchain(index) || image->imageRect.extent.width != (int32_t)(index * 10))
            return XR_ERROR_VALIDATION_FAILURE;
    }
    if (with_hud) {
        if (end->layers[1]->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return XR_ERROR_VALIDATION_FAILURE;
        const XrCompositionLayerQuad *hud = (const void *)end->layers[1];
        if (hud->subImage.swapchain != swapchain(7) ||
            hud->layerFlags != XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT ||
            hud->space != (XrSpace)(uintptr_t)1 || hud->pose.position.y >= 0 ||
            hud->size.height != hud->size.width * .75f)
            return XR_ERROR_VALIDATION_FAILURE;
    }
    if (scoped) {
        unsigned index = with_hud ? 2 : 1;
        if (end->layers[index]->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return XR_ERROR_VALIDATION_FAILURE;
        const XrCompositionLayerQuad *scope = (const void *)end->layers[index];
        if (scope->subImage.swapchain != swapchain(6) || scope->subImage.imageRect.extent.width != 512 ||
            scope->space != (XrSpace)(uintptr_t)1 || scope->eyeVisibility != XR_EYE_VISIBILITY_BOTH ||
            scope->size.width != VR_SCOPE_WIDTH_M || scope->size.height != VR_SCOPE_WIDTH_M ||
            scope->pose.position.z != -VR_SCOPE_DISTANCE_M)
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
    vr.head = (XrSpace)(uintptr_t)1;
    vr.scope = (VrImage){.swapchain = swapchain(6), .width = 512, .height = 512};
    vr.begun = vr.scope_ready = true;
    expected = SCOPED;
    if (!vr_end_frame(&vr, true, false) || vr.scope_ready) return 4;
    vr.begun = true;
    expected = REGULAR;
    if (!vr_end_frame(&vr, true, false)) return 5;
    vr.begun = vr.scope_ready = true;
    expected = PANEL;
    if (!vr_end_frame(&vr, false, true) || vr.scope_ready) return 6;
    vr.begun = vr.scope_ready = vr.foveated_frame = true;
    expected = FOVEATED_SCOPED;
    if (!vr_end_frame(&vr, true, false) || vr.foveated_frame || vr.scope_ready) return 7;
    vr.hud = (VrImage){.swapchain = swapchain(7), .width = 960, .height = 540};
    vr.hud_width = 800;
    vr.hud_height = 600;
    vr.max_layers = 2;
    vr.begun = vr.hud_ready = true;
    expected = WITH_HUD;
    if (!vr_end_frame(&vr, true, false) || vr.hud_ready) return 8;
    vr.begun = vr.scope_ready = vr.hud_ready = true;
    expected = SCOPED;
    if (!vr_end_frame(&vr, true, false) || vr.hud_ready) return 9;
    vr.max_layers = 3;
    vr.begun = vr.scope_ready = vr.hud_ready = vr.foveated_frame = true;
    expected = FOVEATED_ALL;
    if (!vr_end_frame(&vr, true, false) || vr.hud_ready || vr.scope_ready) return 10;
    vr.begun = vr.hud_ready = true;
    expected = PANEL;
    if (!vr_end_frame(&vr, false, true) || vr.hud_ready) return 11;
    return 0;
}
