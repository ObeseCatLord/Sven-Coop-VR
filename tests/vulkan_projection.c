#include "session.h"
#include "scope_view.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

static enum {
    REGULAR, FOVEATED, PANEL, ANCHORED_PANEL, SCOPED, SCOPED_WITH_HUD, FOVEATED_SCOPED, WITH_HUD,
    FOVEATED_ALL, WRIST, WRIST_DOCKED, EMPTY
} expected;
static unsigned ended_empty;
static unsigned swapchains_created, swapchains_counted, swapchains_destroyed;
static bool focus_cycle;
static XrEventDataReferenceSpaceChangePending origin_events[3];
static unsigned origin_event_next, origin_event_count;
static XrTime display_time;
static XrResult wait_result = XR_SUCCESS, sync_result = XR_SUCCESS;
static XrResult compositor_result = XR_SUCCESS;
static XrBool32 should_render = XR_TRUE;
static XrViewStateFlags view_flags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
    XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
static float trigger;
static unsigned action_syncs;

XRAPI_ATTR XrResult XRAPI_CALL xrPollEvent(XrInstance instance, XrEventDataBuffer *event)
{
    (void)instance;
    static bool regain;
    if (origin_event_next < origin_event_count) {
        const XrEventDataReferenceSpaceChangePending *change = &origin_events[origin_event_next++];
        memcpy(event, change, sizeof(*change));
        return XR_SUCCESS;
    }
    if (!focus_cycle) return XR_EVENT_UNAVAILABLE;
    XrEventDataSessionStateChanged change = {.type = XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED,
        .session = (XrSession)(uintptr_t)1,
        .state = regain ? XR_SESSION_STATE_FOCUSED : XR_SESSION_STATE_VISIBLE};
    memcpy(event, &change, sizeof(change));
    if (regain) focus_cycle = false;
    regain = !regain;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrWaitFrame(XrSession session, const XrFrameWaitInfo *wait, XrFrameState *state)
{
    (void)session;
    (void)wait;
    state->shouldRender = should_render;
    state->predictedDisplayTime = display_time;
    return wait_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrBeginFrame(XrSession session, const XrFrameBeginInfo *begin)
{
    (void)session;
    (void)begin;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrLocateViews(XrSession session, const XrViewLocateInfo *locate,
    XrViewState *state, uint32_t capacity, uint32_t *count, XrView *views)
{
    (void)session;
    (void)locate;
    (void)capacity;
    (void)views;
    state->viewStateFlags = view_flags;
    *count = 2;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrSyncActions(XrSession session, const XrActionsSyncInfo *info)
{
    (void)session;
    (void)info;
    ++action_syncs;
    return sync_result;
}

#define INACTIVE_ACTION_STATE(kind) \
    XRAPI_ATTR XrResult XRAPI_CALL xrGetActionState##kind(XrSession session, \
        const XrActionStateGetInfo *info, XrActionState##kind *state) \
    { (void)session; (void)info; state->isActive = XR_FALSE; return XR_SUCCESS; }
INACTIVE_ACTION_STATE(Boolean)
INACTIVE_ACTION_STATE(Vector2f)
#undef INACTIVE_ACTION_STATE

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStatePose(XrSession session,
    const XrActionStateGetInfo *info, XrActionStatePose *state)
{
    (void)session;
    state->isActive = info->action == (XrAction)(uintptr_t)2;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrLocateSpace(XrSpace space, XrSpace base, XrTime time,
    XrSpaceLocation *location)
{
    (void)base;
    (void)time;
    if ((uintptr_t)space != 3 && (uintptr_t)space != 4) return XR_ERROR_HANDLE_INVALID;
    location->locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT |
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    location->pose = (XrPosef){.orientation.w = 1};
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateFloat(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateFloat *state)
{
    (void)session;
    state->isActive = info->action == (XrAction)(uintptr_t)1;
    state->currentState = trigger;
    return XR_SUCCESS;
}

static XrSwapchain swapchain(unsigned index)
{
    return (XrSwapchain)(uintptr_t)index;
}

XRAPI_ATTR XrResult XRAPI_CALL xrCreateSwapchain(XrSession session,
    const XrSwapchainCreateInfo *info, XrSwapchain *handle)
{
    (void)session;
    (void)info;
    *handle = swapchain(++swapchains_created);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEnumerateSwapchainImages(XrSwapchain handle, uint32_t capacity,
    uint32_t *count, XrSwapchainImageBaseHeader *images)
{
    if (handle != swapchain(1) || capacity || images) return XR_ERROR_VALIDATION_FAILURE;
    ++swapchains_counted;
    *count = 1;
    return XR_SESSION_LOSS_PENDING;
}

XRAPI_ATTR XrResult XRAPI_CALL xrDestroySwapchain(XrSwapchain handle)
{
    if (handle != swapchain(1)) return XR_ERROR_HANDLE_INVALID;
    ++swapchains_destroyed;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrEndFrame(XrSession session, const XrFrameEndInfo *end)
{
    (void)session;
    if (expected == EMPTY) {
        if (end->layerCount || end->layers) return XR_ERROR_VALIDATION_FAILURE;
        ++ended_empty;
        return XR_SUCCESS;
    }
    bool scoped = expected == SCOPED || expected == SCOPED_WITH_HUD ||
        expected == FOVEATED_SCOPED || expected == FOVEATED_ALL;
    bool foveated = expected == FOVEATED || expected == FOVEATED_SCOPED || expected == FOVEATED_ALL;
    bool with_hud = expected == WITH_HUD || expected == SCOPED_WITH_HUD || expected == FOVEATED_ALL;
    bool wrist = expected == WRIST || expected == WRIST_DOCKED;
    if (end->layerCount != 1u + scoped + with_hud + 3u*wrist || !end->layers) return XR_ERROR_VALIDATION_FAILURE;
    if (expected == PANEL || expected == ANCHORED_PANEL) {
        if (end->layers[0]->type != XR_TYPE_COMPOSITION_LAYER_QUAD) return XR_ERROR_VALIDATION_FAILURE;
        const XrCompositionLayerQuad *panel = (const void *)end->layers[0];
        if (panel->subImage.swapchain != swapchain(5)) return XR_ERROR_VALIDATION_FAILURE;
        if (expected == ANCHORED_PANEL) {
            if (panel->space != (XrSpace)(uintptr_t)2 ||
                fabsf(panel->pose.position.x - 3) > .001f ||
                fabsf(panel->pose.position.y - 1.5f) > .001f ||
                fabsf(panel->pose.position.z - 3) > .001f ||
                fabsf(panel->pose.orientation.y + .70710678f) > .001f ||
                fabsf(panel->pose.orientation.w - .70710678f) > .001f ||
                panel->pose.orientation.x || panel->pose.orientation.z)
                return XR_ERROR_VALIDATION_FAILURE;
        }
        return XR_SUCCESS;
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
    if (wrist) {
        const XrCompositionLayerQuad *upper = (const void *)end->layers[1];
        const XrCompositionLayerQuad *status = (const void *)end->layers[2];
        const XrCompositionLayerQuad *ammo = (const void *)end->layers[3];
        if (upper->type != XR_TYPE_COMPOSITION_LAYER_QUAD || upper->space != (XrSpace)(uintptr_t)1 ||
            upper->subImage.swapchain != swapchain(7) || upper->subImage.imageRect.offset.x != 1 ||
            upper->subImage.imageRect.extent.width != 1 || upper->pose.position.x >= 0)
            return XR_ERROR_VALIDATION_FAILURE;
        if (status->type != XR_TYPE_COMPOSITION_LAYER_QUAD || ammo->type != XR_TYPE_COMPOSITION_LAYER_QUAD ||
            status->space != (XrSpace)(uintptr_t)2 || ammo->space != status->space ||
            status->subImage.imageRect.offset.x != 2 || ammo->subImage.imageRect.offset.x != 16 ||
            fabsf(status->size.width - .0015f) > .000001f)
            return XR_ERROR_VALIDATION_FAILURE;
        if (expected == WRIST && (!(status->pose.position.x < 0) || !(ammo->pose.position.x > 0) ||
            !(status->pose.orientation.y > 0) || !(ammo->pose.orientation.y < 0) ||
            fabsf(status->pose.position.y - (-.465f)) > .000001f ||
            fabsf(ammo->pose.position.y - (-.48f)) > .000001f))
            return XR_ERROR_VALIDATION_FAILURE;
        if (expected == WRIST_DOCKED && (!(status->pose.position.x < 0) ||
            status->pose.position.x != ammo->pose.position.x ||
            !(status->pose.position.y < ammo->pose.position.y) || !(ammo->pose.orientation.y > 0)))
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
    return compositor_result;
}

static bool interrupted_input(void)
{
    VrSession vr = {.session = (XrSession)(uintptr_t)1, .running = true, .focused = true};
    vr.controls.actions[VR_TRIGGER] = (XrAction)(uintptr_t)1;
    vr.controls.actions[VR_AIM] = (XrAction)(uintptr_t)2;
    vr.controls.aim[0] = (XrSpace)(uintptr_t)3;
    vr.controls.aim[1] = (XrSpace)(uintptr_t)4;
    vr.panel.swapchain = swapchain(5);
    expected = PANEL;
    for (unsigned i = 0; i < 2; ++i) {
        trigger = 1;
        if (!vr_begin_frame(&vr) || !vr.render || !vr.position_tracked || vr.hands[1].trigger != 1 ||
            !vr_end_frame(&vr, false, true)) return false;
        if (i == 0) {
            focus_cycle = true;
            trigger = 0;
            unsigned before = action_syncs;
            if (!vr_begin_frame(&vr) || !vr.focused || !vr.render || !isnan(vr.hands[1].trigger) ||
                action_syncs != before || !vr_end_frame(&vr, false, true)) return false;
            trigger = 1;
        } else {
            /* Fail before OpenXR begins a frame, with a previously held trigger. */
            wait_result = XR_ERROR_RUNTIME_FAILURE;
            if (vr_begin_frame(&vr) || vr.begun || vr.render || vr.position_tracked || vr.hands[1].trigger > 0)
                return false;
            wait_result = XR_SUCCESS;
        }
        if (!vr_begin_frame(&vr) || !vr.focused || !vr.render || !isnan(vr.hands[1].trigger) ||
            !vr_end_frame(&vr, false, true)) return false;
        trigger = 0;
        if (!vr_begin_frame(&vr) || vr.hands[1].trigger != 0 || !vr_end_frame(&vr, false, true)) return false;
    }
    trigger = 1;
    return vr_begin_frame(&vr) && vr.hands[1].trigger == 1 && vr_end_frame(&vr, false, true);
}

static bool reference_space_change(void)
{
    VrSession vr = {.session = (XrSession)(uintptr_t)1, .running = true, .focused = true};
    vr.controls.actions[VR_TRIGGER] = (XrAction)(uintptr_t)1;
    vr.controls.actions[VR_AIM] = (XrAction)(uintptr_t)2;
    vr.controls.aim[0] = (XrSpace)(uintptr_t)3;
    vr.controls.aim[1] = (XrSpace)(uintptr_t)4;
    vr.panel.swapchain = swapchain(5);
    expected = PANEL;
    trigger = 1;

    origin_events[0] = (XrEventDataReferenceSpaceChangePending){
        .type = XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING, .session = vr.session,
        .referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE, .changeTime = 10};
    origin_event_next = 0;
    origin_event_count = 1;
    display_time = 10;
    if (!vr_begin_frame(&vr) || vr.local_origin_changed || vr.local_origin_count ||
        vr.hands[1].trigger != 1 || !vr_end_frame(&vr, false, true)) return false;

    origin_events[0].referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    origin_events[0].changeTime = 23;
    origin_events[1] = origin_events[0];
    origin_events[1].changeTime = 20;
    origin_events[2] = origin_events[0];
    origin_event_next = 0;
    origin_event_count = 3;
    display_time = 19;
    if (!vr_begin_frame(&vr) || vr.local_origin_changed || vr.local_origin_count != 2 ||
        vr.hands[1].trigger != 1 || !vr_end_frame(&vr, false, true)) return false;

    vr.panel_anchor.active = true;
    display_time = 20;
    unsigned synced = action_syncs;
    if (!vr_begin_frame(&vr) || !vr.render || !vr.local_origin_changed || vr.local_origin_count != 1 ||
        vr.panel_anchor.active || !isnan(vr.hands[1].trigger) || action_syncs != synced ||
        !vr_end_frame(&vr, false, true)) return false;

    ++display_time;
    if (!vr_begin_frame(&vr) || vr.local_origin_changed || !isnan(vr.hands[1].trigger) ||
        !vr_end_frame(&vr, false, true)) return false;
    trigger = 0;
    ++display_time;
    if (!vr_begin_frame(&vr) || vr.local_origin_changed || vr.hands[1].trigger != 0 ||
        !vr_end_frame(&vr, false, true)) return false;

    vr.panel_anchor.active = true;
    ++display_time;
    synced = action_syncs;
    if (!vr_begin_frame(&vr) || !vr.render || !vr.local_origin_changed || vr.local_origin_count ||
        vr.panel_anchor.active || !isnan(vr.hands[1].trigger) || action_syncs != synced ||
        !vr_end_frame(&vr, false, true)) return false;
    ++display_time;
    return vr_begin_frame(&vr) && !vr.local_origin_changed && vr.hands[1].trigger == 0 &&
        vr_end_frame(&vr, false, true);
}

static bool lost_controller_session(void)
{
    const XrResult errors[] = {XR_SESSION_LOSS_PENDING, XR_ERROR_SESSION_LOST, XR_ERROR_INSTANCE_LOST};
    for (unsigned i = 0; i < sizeof(errors)/sizeof(*errors); ++i) {
        VrSession vr = {.session = (XrSession)(uintptr_t)1, .running = true, .focused = true};
        sync_result = errors[i];
        unsigned prior = ended_empty;
        expected = EMPTY;
        if (!vr_begin_frame(&vr) || !vr.begun || !vr.stopping || vr.render ||
            vr.focused || vr.position_tracked || !isnan(vr.hands[0].trigger) ||
            !isnan(vr.hands[1].squeeze))
            return false;
        vr_end_frame(&vr, true, true);
        if (ended_empty != prior + 1 || vr_begin_frame(&vr) || vr.begun) return false;
    }
    sync_result = XR_SUCCESS;
    return true;
}

static bool head_tracking_flags(void)
{
    VrSession vr = {.session = (XrSession)(uintptr_t)1, .running = true, .focused = true};
    expected = EMPTY;
    unsigned prior = ended_empty;
    if (!vr_begin_frame(&vr) || !vr.render || vr.head_orientation_lost) return false;
    vr_end_frame(&vr, false, false);

    view_flags &= ~XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    if (!vr_begin_frame(&vr) || !vr.render || !vr.head_orientation_lost) return false;
    vr_end_frame(&vr, false, false);

    should_render = XR_FALSE;
    if (!vr_begin_frame(&vr) || vr.render || vr.head_orientation_lost) return false;
    vr_end_frame(&vr, false, false);

    should_render = XR_TRUE;
    view_flags &= ~XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    if (!vr_begin_frame(&vr) || vr.render || !vr.head_orientation_lost) return false;
    vr_end_frame(&vr, false, false);
    return ended_empty == prior + 4;
}

static bool scope_layer_recovery(void)
{
    VrSession vr = {.max_layers = 3, .head = (XrSpace)(uintptr_t)1,
        .eyes = {{.swapchain = swapchain(1), .width = 10}, {.swapchain = swapchain(2), .width = 20}},
        .scope = {.swapchain = swapchain(6), .width = 512, .height = 512},
        .hud = {.swapchain = swapchain(7), .width = 960, .height = 540},
        .hud_width = 800, .hud_height = 600};

    vr.begun = vr.hud_ready = vr.scope_ready = true;
    expected = SCOPED_WITH_HUD;
    compositor_result = XR_ERROR_LAYER_LIMIT_EXCEEDED;
    if (vr_end_frame(&vr, true, false) || !vr.scope_layer_exclusive || !vr_session_has_scope(&vr))
        return false;

    vr.begun = vr.hud_ready = vr.scope_ready = true;
    expected = SCOPED;
    compositor_result = XR_SUCCESS;
    if (!vr_end_frame(&vr, true, false)) return false;

    vr.begun = vr.hud_ready = true;
    expected = WITH_HUD;
    if (!vr_end_frame(&vr, true, false)) return false;

    vr.begun = vr.hud_ready = vr.scope_ready = true;
    expected = SCOPED;
    compositor_result = XR_ERROR_LAYER_INVALID;
    if (vr_end_frame(&vr, true, false) || vr_session_has_scope(&vr)) return false;

    vr.begun = vr.hud_ready = vr.scope_ready = true;
    expected = WITH_HUD;
    compositor_result = XR_SUCCESS;
    if (!vr_end_frame(&vr, true, false)) return false;

    vr.begun = vr.scope_ready = true;
    vr.scope_layer_unavailable = false;
    vr.max_layers = 1;
    expected = REGULAR;
    return !vr_session_has_scope(&vr) && vr_end_frame(&vr, true, false);
}

int main(void)
{
    VrSession vr = {.begun = true, .render = true, .max_layers = 3, .foveated_frame = VrFoveatedEyeTracked};
    for (unsigned i = 0; i < 2; ++i) {
        vr.eyes[i].swapchain = swapchain(i + 1);
        vr.eyes[i].width = (int)(i + 1) * 10;
        vr.foveated_eyes[i].handle = swapchain(i + 3);
        vr.foveated_eyes[i].extent.width = (i + 3) * 10;
    }
    vr.panel.swapchain = swapchain(5);
    expected = FOVEATED;
    compositor_result = XR_ERROR_LAYER_INVALID;
    if (vr_end_frame(&vr, true, false) || vr.reported_foveated_layers || vr.foveated_frame ||
        vr.foveated_rejections != 1) return 23;
    VrSession persistent = vr;
    persistent.begun = true;
    persistent.foveated_frame = VrFoveatedEyeTracked;
    if (vr_end_frame(&persistent, true, false) || persistent.foveated_rejections != 2 ||
        persistent.stopping) return 70;
    compositor_result = XR_SUCCESS;
    vr.begun = true;
    vr.foveated_frame = VrFoveatedEyeTracked;
    if (!vr_end_frame(&vr, true, false) || vr.foveated_frame || vr.begun || vr.render)
        return 1;
    unsigned accepted_tracking = vr.reported_foveated_layers;
    if (!accepted_tracking || vr.foveated_rejections) return 24;
    vr.begun = true;
    expected = REGULAR;
    if (!vr_end_frame(&vr, true, false)) return 2;
    vr.begun = true;
    vr.foveated_frame = VrFoveatedFixed;
    expected = PANEL;
    if (!vr_end_frame(&vr, false, true) || vr.reported_foveated_layers != accepted_tracking) return 3;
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
    vr.begun = vr.scope_ready = true;
    vr.foveated_frame = VrFoveatedFixed;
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
    unsigned accepted_scope = vr.reported_foveated_layers;
    if (accepted_scope == accepted_tracking) return 25;
    vr.begun = vr.scope_ready = vr.hud_ready = true;
    vr.foveated_frame = VrFoveatedEyeTracked;
    expected = FOVEATED_ALL;
    if (!vr_end_frame(&vr, true, false) || vr.hud_ready || vr.scope_ready) return 10;
    unsigned accepted_overlays = vr.reported_foveated_layers;
    if (accepted_overlays == accepted_scope) return 26;
    vr.begun = vr.hud_ready = true;
    expected = PANEL;
    if (!vr_end_frame(&vr, false, true) || vr.hud_ready) return 11;
    unsigned char pixels[20*16*4] = {0};
    pixels[(3*20+1)*4+3] = 200;
    pixels[(13*20+2)*4+3] = 255;
    pixels[(15*20+4)*4+3] = 1;
    pixels[(14*20+16)*4+3] = 255;
    vr_hud_split_rects(vr.hud_regions, pixels, 20, 16, false);
    if (vr.hud_regions[VrHudStatus].extent.height != 3 || vr.hud_regions[VrHudCenter].extent.width)
        return 12;
    vr.hud.width = 20;
    vr.hud.height = 16;
    vr.local = (XrSpace)(uintptr_t)2;
    vr.hud_wrist = vr.focused = vr.position_tracked = true;
    vr.hud_weapon_hand = 1;
    vr.max_layers = 4;
    for (unsigned i = 0; i < 2; ++i)
        vr.hands[i] = (VrHand){.grip_valid = true, .aim_valid = true,
            .grip = {.position = {i == 0 ? -.27f : .24f, -.3f, -.45f}}, .aim.orientation.w = 1};
    vr.begun = vr.hud_ready = true;
    expected = WRIST;
    vr.eye_height_adjust = .20f;
    if (!vr_end_frame(&vr, true, false) || vr.eye_height_adjust != 0) return 13;
    vr.begun = vr.hud_ready = vr.hud_docked = true;
    vr.hud_weapon_hand = 0;
    vr.hands[1].aim_valid = false;
    expected = WRIST_DOCKED;
    if (!vr_end_frame(&vr, true, false)) return 14;
    vr.hud_docked = false;
    vr.begun = vr.hud_ready = true;
    expected = WITH_HUD;
    if (!vr_end_frame(&vr, true, false)) return 15;
    vr.hands[1].aim_valid = true;
    vr.begun = vr.hud_ready = vr.scope_ready = true;
    vr.foveated_frame = VrFoveatedEyeTracked;
    expected = FOVEATED_ALL;
    if (!vr_end_frame(&vr, true, false) || vr.reported_foveated_layers != accepted_overlays) return 16;
    vr.begun = vr.hud_ready = true;
    vr.max_layers = 2;
    expected = WITH_HUD;
    if (!vr_end_frame(&vr, true, false)) return 17;
    vr.begun = vr.hud_ready = vr.scope_ready = true;
    vr.foveated_frame = VrFoveatedFixed;
    vr.world_dark = .5f;
    expected = FOVEATED;
    if (!vr_end_frame(&vr, true, false)) return 18;
    vr.begun = true;
    vr.local = (XrSpace)(uintptr_t)2;
    vr.panel_layout = (VrPanelLayout){2, 1.5f, 2, -.25f};
    vr_panel_anchor_update(&vr.panel_anchor, true, (float[3]){1, 1.75f, 3}, -1.57079633f, NAN);
    expected = ANCHORED_PANEL;
    if (!vr_end_frame(&vr, false, true)) return 19;
    VrSession closing = {.begun = true, .stopping = true};
    expected = EMPTY;
    vr_session_destroy(&closing);
    if (ended_empty != 1 || closing.begun) return 20;
    VrSession lost = {.session = (XrSession)(uintptr_t)1, .eye_format = 1};
    for (unsigned i = 0; i < 2; ++i)
        lost.eyes[i].width = lost.eyes[i].height = 16;
    if (vr_session_prepare_ordinary_eyes(&lost) || !lost.stopping ||
        lost.eyes[0].swapchain || lost.eyes[1].swapchain ||
        swapchains_created != 1 || swapchains_counted != 1 || swapchains_destroyed != 1)
        return 21;
    if (!interrupted_input()) return 22;
    if (!reference_space_change()) return 27;
    if (!lost_controller_session()) return 24;
    if (!head_tracking_flags()) return 28;
    if (!scope_layer_recovery()) return 29;
    return 0;
}
