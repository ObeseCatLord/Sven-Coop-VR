#ifndef SVENVR_XR_PROBE_BINDINGS_H
#define SVENVR_XR_PROBE_BINDINGS_H

#include "controls.h"
#include "xr_proc.h"

typedef struct {
    const char *name;
    XrActionType type;
    bool frame_required;
} ProbeBinding;

static const ProbeBinding probe_bindings[VR_ACTION_COUNT] = {
    [VR_GRIP] = {"Grip pose", XR_ACTION_TYPE_POSE_INPUT},
    [VR_AIM] = {"Aim pose", XR_ACTION_TYPE_POSE_INPUT},
    [VR_TRIGGER] = {"Trigger", XR_ACTION_TYPE_FLOAT_INPUT, true},
    [VR_SQUEEZE] = {"Squeeze", XR_ACTION_TYPE_FLOAT_INPUT, true},
    [VR_STICK] = {"Movement axis", XR_ACTION_TYPE_VECTOR2F_INPUT, true},
    [VR_STICK_CLICK] = {"Stick click", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_PRIMARY] = {"First button", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_SECONDARY] = {"Second button", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_MENU] = {"Menu", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_BUMPER] = {"Bumper", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_HAPTIC] = {"Haptics", XR_ACTION_TYPE_VIBRATION_OUTPUT},
    [VR_SQUEEZE_CLICK] = {"Grip click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_TRIGGER_CLICK] = {"Trigger click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_TRACKPAD_TOUCH] = {"Trackpad touch", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_PAD_POSITION] = {"Separate trackpad", XR_ACTION_TYPE_VECTOR2F_INPUT},
    [VR_PAD_CLICK] = {"Trackpad click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    [VR_KEYBOARD] = {"Keyboard", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
    [VR_SCOREBOARD] = {"Scoreboard", XR_ACTION_TYPE_BOOLEAN_INPUT, true},
};

static inline XrResult probe_input_active(XrSession session, const XrActionStateGetInfo *action,
    XrActionType type, bool *active)
{
    if (type == XR_ACTION_TYPE_FLOAT_INPUT) {
        XrActionStateFloat state = {.type = XR_TYPE_ACTION_STATE_FLOAT};
        XrResult result = xrGetActionStateFloat(session, action, &state);
        *active = result == XR_SUCCESS && state.isActive;
        return result;
    }
    if (type == XR_ACTION_TYPE_VECTOR2F_INPUT) {
        XrActionStateVector2f state = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
        XrResult result = xrGetActionStateVector2f(session, action, &state);
        *active = result == XR_SUCCESS && state.isActive;
        return result;
    }
    XrActionStateBoolean state = {.type = XR_TYPE_ACTION_STATE_BOOLEAN};
    XrResult result = xrGetActionStateBoolean(session, action, &state);
    *active = result == XR_SUCCESS && state.isActive;
    return result;
}

/* Rebuild the missing masks on every sync. Readiness must hold for both hands
 * at once. Session loss stops the check before querying any more actions. */
static inline XrResult probe_frame_bindings(XrSession session, const VrControls *controls, uint32_t missing[2])
{
    missing[0] = missing[1] = 0;
    for (unsigned i = 0; i < VR_ACTION_COUNT; ++i) {
        const ProbeBinding *binding = &probe_bindings[i];
        if (!binding->frame_required) continue;
        for (unsigned hand = 0; hand < 2; ++hand) {
            XrActionStateGetInfo action = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
                .action = controls->actions[i], .subactionPath = controls->hands[hand]};
            bool active;
            XrResult result = probe_input_active(session, &action, binding->type, &active);
            if (vr_xr_session_lost(result)) return result;
            if (!active) missing[hand] |= 1u << i;
        }
    }
    return XR_SUCCESS;
}

#endif
