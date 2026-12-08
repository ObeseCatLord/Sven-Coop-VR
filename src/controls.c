#include "diagnostics.h"
#include "controls.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *const action_names[] = {
    "grip_pose", "aim_pose", "trigger", "squeeze", "stick", "stick_click",
    "primary", "secondary", "menu", "bumper", "haptic", "squeeze_click",
    "trigger_click", "trackpad_touch"
};
static const XrActionType action_types[] = {
    XR_ACTION_TYPE_POSE_INPUT, XR_ACTION_TYPE_POSE_INPUT,
    XR_ACTION_TYPE_FLOAT_INPUT, XR_ACTION_TYPE_FLOAT_INPUT,
    XR_ACTION_TYPE_VECTOR2F_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_VIBRATION_OUTPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT
};

typedef struct {
    const char *path;
    const char *left[VR_ACTION_COUNT];
    const char *right[VR_ACTION_COUNT];
} Profile;

static const Profile frame = {SVENVR_FRAME_PROFILE,
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/dpad_down/click",
     "/input/dpad_right/click", "/input/view/click", "/input/bumper/click", "/output/haptic"},
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/a/click",
     "/input/b/click", "/input/menu/click", "/input/bumper/click", "/output/haptic"}};

static const Profile touch = {"/interaction_profiles/oculus/touch_controller",
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/x/click", "/input/y/click",
     "/input/menu/click", NULL, "/output/haptic"},
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/a/click", "/input/b/click",
     NULL, NULL, "/output/haptic"}};

static const Profile index_profile = {"/interaction_profiles/valve/index_controller",
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/a/click", "/input/b/click",
     NULL, NULL, "/output/haptic"},
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", "/input/squeeze/value",
     "/input/thumbstick", "/input/thumbstick/click", "/input/a/click", "/input/b/click",
     NULL, NULL, "/output/haptic"}};

static const Profile wmr = {"/interaction_profiles/microsoft/motion_controller",
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", NULL,
     "/input/thumbstick", "/input/thumbstick/click", "/input/trackpad/click", NULL,
     "/input/menu/click", NULL, "/output/haptic", "/input/squeeze/click"},
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", NULL,
     "/input/thumbstick", "/input/thumbstick/click", "/input/trackpad/click", NULL,
     "/input/menu/click", NULL, "/output/haptic", "/input/squeeze/click"}};

static const Profile vive = {"/interaction_profiles/htc/vive_controller",
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", NULL,
     "/input/trackpad", NULL, "/input/trackpad/click", NULL,
     "/input/menu/click", NULL, "/output/haptic", "/input/squeeze/click",
     NULL, "/input/trackpad/touch"},
    {"/input/grip/pose", "/input/aim/pose", "/input/trigger/value", NULL,
     "/input/trackpad", NULL, "/input/trackpad/click", NULL,
     "/input/menu/click", NULL, "/output/haptic", "/input/squeeze/click",
     NULL, "/input/trackpad/touch"}};

static const Profile simple = {"/interaction_profiles/khr/simple_controller",
    {[VR_GRIP] = "/input/grip/pose", [VR_AIM] = "/input/aim/pose",
     [VR_MENU] = "/input/menu/click", [VR_HAPTIC] = "/output/haptic",
     [VR_TRIGGER_CLICK] = "/input/select/click"},
    {[VR_GRIP] = "/input/grip/pose", [VR_AIM] = "/input/aim/pose",
     [VR_MENU] = "/input/menu/click", [VR_HAPTIC] = "/output/haptic",
     [VR_TRIGGER_CLICK] = "/input/select/click"}};

static const char *const hand_paths[] = {"/user/hand/left", "/user/hand/right"};

static XrResult suggest(const VrControls *controls, XrInstance instance, const Profile *profile)
{
    XrActionSuggestedBinding bindings[2 * VR_ACTION_COUNT];
    XrInteractionProfileSuggestedBinding info = {.type = XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    XrResult result = xrStringToPath(instance, profile->path, &info.interactionProfile);
    if (XR_FAILED(result)) return result;
    for (unsigned hand = 0; hand < 2; ++hand) {
        const char *const *paths = hand == 0 ? profile->left : profile->right;
        for (unsigned action = 0; action < VR_ACTION_COUNT; ++action) {
            if (!paths[action]) continue;
            char path[XR_MAX_PATH_LENGTH];
            snprintf(path, sizeof(path), "%s%s", hand_paths[hand], paths[action]);
            XrActionSuggestedBinding *binding = &bindings[info.countSuggestedBindings++];
            binding->action = controls->actions[action];
            result = xrStringToPath(instance, path, &binding->binding);
            if (XR_FAILED(result)) return result;
        }
    }
    info.suggestedBindings = bindings;
    return xrSuggestInteractionProfileBindings(instance, &info);
}

XrResult vr_controls_create(VrControls *controls, XrInstance instance, bool frame_supported)
{
    XrActionSetCreateInfo set = {.type = XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy(set.actionSetName, "sven_vr");
    strcpy(set.localizedActionSetName, "Sven Co-op VR");
    XrResult result = xrCreateActionSet(instance, &set, &controls->set);
    if (XR_FAILED(result)) return result;
    for (unsigned hand = 0; hand < 2; ++hand) {
        result = xrStringToPath(instance, hand_paths[hand], &controls->hands[hand]);
        if (XR_FAILED(result)) return result;
    }
    for (unsigned i = 0; i < VR_ACTION_COUNT; ++i) {
        XrActionCreateInfo info = {.type = XR_TYPE_ACTION_CREATE_INFO};
        strcpy(info.actionName, action_names[i]);
        strcpy(info.localizedActionName, action_names[i]);
        info.actionType = action_types[i];
        info.countSubactionPaths = 2;
        info.subactionPaths = controls->hands;
        result = xrCreateAction(controls->set, &info, &controls->actions[i]);
        if (XR_FAILED(result)) return result;
    }
    suggest(controls, instance, &touch);
    suggest(controls, instance, &index_profile);
    suggest(controls, instance, &wmr);
    suggest(controls, instance, &vive);
    suggest(controls, instance, &simple);
    if (frame_supported) {
        result = suggest(controls, instance, &frame);
        vr_log("SvenVR: Steam Frame native bindings result %d\n", (int)result);
    }
    return XR_SUCCESS;
}

XrResult vr_controls_attach(VrControls *controls, XrSession session)
{
    for (unsigned hand = 0; hand < 2; ++hand) {
        XrActionSpaceCreateInfo info = {.type = XR_TYPE_ACTION_SPACE_CREATE_INFO};
        info.subactionPath = controls->hands[hand];
        info.poseInActionSpace.orientation.w = 1.0f;
        info.action = controls->actions[VR_GRIP];
        XrResult result = xrCreateActionSpace(session, &info, &controls->grip[hand]);
        if (XR_FAILED(result)) return result;
        info.action = controls->actions[VR_AIM];
        result = xrCreateActionSpace(session, &info, &controls->aim[hand]);
        if (XR_FAILED(result)) return result;
    }
    XrSessionActionSetsAttachInfo attach = {.type = XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO,
        .countActionSets = 1, .actionSets = &controls->set};
    return xrAttachSessionActionSets(session, &attach);
}

static bool pose(XrSpace source, XrSpace base, XrTime time, XrPosef *out)
{
    XrSpaceLocation location = {.type = XR_TYPE_SPACE_LOCATION};
    const XrSpaceLocationFlags required = XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                         XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
    if (XR_FAILED(xrLocateSpace(source, base, time, &location)) ||
        (location.locationFlags & required) != required) return false;
    *out = location.pose;
    return true;
}

static float analog(const VrControls *controls, XrSession session, unsigned hand, VrAction action)
{
    XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
        .action = controls->actions[action], .subactionPath = controls->hands[hand]};
    XrActionStateFloat value = {.type = XR_TYPE_ACTION_STATE_FLOAT};
    return XR_SUCCEEDED(xrGetActionStateFloat(session, &info, &value)) && value.isActive ?
        value.currentState : 0.0f;
}

static XrActionStateBoolean button_state(const VrControls *controls, XrSession session,
                                        unsigned hand, VrAction action)
{
    XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
        .action = controls->actions[action], .subactionPath = controls->hands[hand]};
    XrActionStateBoolean value = {.type = XR_TYPE_ACTION_STATE_BOOLEAN};
    if (XR_FAILED(xrGetActionStateBoolean(session, &info, &value)))
        return (XrActionStateBoolean){0};
    return value;
}

static bool button(const VrControls *controls, XrSession session, unsigned hand, VrAction action)
{
    XrActionStateBoolean state = button_state(controls, session, hand, action);
    return state.isActive && state.currentState;
}

bool vr_controls_read(const VrControls *controls, XrSession session, XrSpace space,
                      XrTime time, VrHand hands[2])
{
    XrActiveActionSet active = {controls->set, XR_NULL_PATH};
    XrActionsSyncInfo sync = {.type = XR_TYPE_ACTIONS_SYNC_INFO,
        .countActiveActionSets = 1, .activeActionSets = &active};
    memset(hands, 0, sizeof(*hands) * 2);
    if (xrSyncActions(session, &sync) != XR_SUCCESS) return false;
    for (unsigned hand = 0; hand < 2; ++hand) {
        VrHand *out = &hands[hand];
        out->grip_valid = pose(controls->grip[hand], space, time, &out->grip);
        out->aim_valid = pose(controls->aim[hand], space, time, &out->aim);
        XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
            .action = controls->actions[VR_STICK], .subactionPath = controls->hands[hand]};
        XrActionStateVector2f stick = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
        XrActionStateBoolean touch_state = button_state(controls, session, hand, VR_TRACKPAD_TOUCH);
        if (XR_SUCCEEDED(xrGetActionStateVector2f(session, &info, &stick)) && stick.isActive) {
            out->stick_active = true;
            if (!touch_state.isActive || touch_state.currentState)
                out->stick = stick.currentState;
        }
        out->trigger = button(controls, session, hand, VR_TRIGGER_CLICK) ?
            1.0f : analog(controls, session, hand, VR_TRIGGER);
        out->squeeze = button(controls, session, hand, VR_SQUEEZE_CLICK) ?
            1.0f : analog(controls, session, hand, VR_SQUEEZE);
        out->stick_click = button(controls, session, hand, VR_STICK_CLICK);
        out->primary = button(controls, session, hand, VR_PRIMARY);
        out->secondary = button(controls, session, hand, VR_SECONDARY);
        out->menu = button(controls, session, hand, VR_MENU);
        out->bumper = button(controls, session, hand, VR_BUMPER);
    }
    return true;
}


void vr_controls_pulse(const VrControls *controls, XrSession session, unsigned hand)
{
    XrHapticActionInfo action = {.type = XR_TYPE_HAPTIC_ACTION_INFO,
        .action = controls->actions[VR_HAPTIC], .subactionPath = controls->hands[hand]};
    XrHapticVibration pulse = {.type = XR_TYPE_HAPTIC_VIBRATION,
        .duration = 18000000, .frequency = XR_FREQUENCY_UNSPECIFIED, .amplitude = .25f};
    xrApplyHapticFeedback(session, &action, (const XrHapticBaseHeader *)&pulse);
}

XrVector3f vr_tracking_rotate(XrQuaternionf q, XrVector3f p)
{
    XrVector3f t = {2*(q.y*p.z-q.z*p.y), 2*(q.z*p.x-q.x*p.z), 2*(q.x*p.y-q.y*p.x)};
    return (XrVector3f){p.x+q.w*t.x+q.y*t.z-q.z*t.y,
                       p.y+q.w*t.y+q.z*t.x-q.x*t.z,
                       p.z+q.w*t.z+q.x*t.y-q.y*t.x};
}

bool vr_controls_aim_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float angles[3])
{
    float q_length = hypotf(hypotf(aim.x, aim.y), hypotf(aim.z, aim.w));
    if (!isfinite(q_length) || fabsf(q_length - 1) > .01f || !isfinite(body_yaw))
        return false;

    XrVector3f look = brace ? *brace : vr_tracking_rotate(aim, (XrVector3f){0, 0, -1});
    XrVector3f right = vr_tracking_rotate(aim, (XrVector3f){1, 0, 0});
    float horizontal = hypotf(look.x, look.z);
    float length = hypotf(horizontal, look.y);
    if (!isfinite(length) || length < .001f) return false;
    float yaw = horizontal > .0001f ? atan2f(-look.x, -look.z) : atan2f(-right.z, right.x);

    XrVector3f flat_right = {cosf(yaw), 0, -sinf(yaw)};
    XrVector3f flat_up = {-flat_right.z * look.y / length, horizontal / length,
                         flat_right.x * look.y / length};
    float right_dot = right.x * flat_right.x + right.z * flat_right.z;
    float up_dot = right.x * flat_up.x + right.y * flat_up.y + right.z * flat_up.z;
    const float degrees = 57.295779513f;
    angles[0] = -atan2f(look.y, horizontal) * degrees;
    angles[1] = (body_yaw + yaw) * degrees;
    angles[2] = -atan2f(up_dot, right_dot) * degrees;
    return true;
}

bool vr_controls_viewmodel_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float angles[3])
{
    if (!vr_controls_aim_angles(aim, brace, body_yaw, angles))
        return false;
    /* Studio model setup flips entity pitch before building its matrix. */
    angles[0] = -angles[0];
    return true;
}

bool vr_controls_brace_aim(VrAimBrace *brace, const VrHand *dominant,
    const VrHand *support, XrVector3f *aim)
{
    if (!dominant->grip_valid || !support->grip_valid) {
        /* Tracking recovery requires a fresh squeeze. */
        *brace = (VrAimBrace){.grip_down = true};
        return false;
    }
    XrVector3f direction = {
        support->grip.position.x - dominant->grip.position.x,
        support->grip.position.y - dominant->grip.position.y,
        support->grip.position.z - dominant->grip.position.z,
    };
    float horizontal = direction.x * direction.x + direction.z * direction.z;
    float distance = horizontal + direction.y * direction.y;
    bool down = support->squeeze > (brace->grip_down ? .55f : .75f);
    if (!down) brace->engaged = false;
    else if (!brace->grip_down) brace->engaged = distance < .50f * .50f;
    brace->grip_down = down;
    if (!brace->engaged || !isfinite(distance) ||
        !(distance > .15f * .15f && horizontal > .000001f))
        return false;
    *aim = direction;
    return true;
}

VrWeaponActions vr_controls_weapon(VrWeaponInput *input, const VrHand *hand,
    bool trigger_consumed, uint32_t now)
{
    const uint32_t reload_window_ms = 200;
    VrWeaponActions actions = {0};
    if (!hand || !hand->aim_valid) {
        *input = (VrWeaponInput){.grip_blocked = true, .trigger_blocked = true};
        return actions;
    }

    if (!hand->grip_valid || !isfinite(hand->squeeze)) {
        input->grip_blocked = true;
        input->grip_down = false;
    } else if (hand->squeeze <= .55f) {
        actions.reload = input->grip_down && now - input->grip_pressed < reload_window_ms;
        input->grip_blocked = input->grip_down = false;
    } else if (hand->squeeze > .75f && !input->grip_blocked && !input->grip_down) {
        input->grip_pressed = now;
        input->grip_down = true;
    }

    actions.shifted = input->grip_down && now - input->grip_pressed >= reload_window_ms;
    if (trigger_consumed || !isfinite(hand->trigger)) {
        input->fire = VR_FIRE_NONE;
        input->trigger_blocked = true;
    } else if (hand->trigger <= .45f) {
        input->fire = VR_FIRE_NONE;
        input->trigger_blocked = false;
    } else if (hand->trigger > .55f && !input->trigger_blocked && input->fire == VR_FIRE_NONE) {
        /* Keep the attack selected at trigger press until the player releases it. */
        input->fire = actions.shifted ? VR_FIRE_SECONDARY : VR_FIRE_PRIMARY;
    }
    actions.fire = input->fire;
    return actions;
}

const char *vr_controls_inventory_step(bool *ready, const VrHand *hand)
{
    if (!hand || !hand->aim_valid || !hand->stick_active ||
        !isfinite(hand->stick.x) || !isfinite(hand->stick.y)) {
        *ready = false;
        return NULL;
    }
    float x = fabsf(hand->stick.x), y = fabsf(hand->stick.y);
    if (x < .30f && y < .30f) *ready = true;
    if (!*ready || x >= .55f || y <= .60f) return NULL;
    *ready = false;
    return hand->stick.y > 0 ? "invprev" : "invnext";
}

VrOneHandActions vr_controls_one_hand(VrOneHandInput *input, const VrHand *hand,
    bool shifted, uint32_t now)
{
    enum { Face1 = 1, Face2 = 2, Stick = 4, JumpDelayMs = 250 };
    VrOneHandActions action = {0};
    if (!hand || !hand->aim_valid) {
        input->buttons = 0;
        input->blocked = Face1 | Face2 | Stick;
        input->shifted = input->inventory_ready = input->duck_toggled = false;
        input->wait_center = true;
        return action;
    }

    unsigned buttons = (hand->primary ? Face1 : 0) | (hand->secondary ? Face2 : 0) |
        (hand->stick_click ? Stick : 0);
    if (shifted != input->shifted) {
        /* Require another press before a held button can change jobs. */
        input->blocked |= input->buttons;
        input->inventory_ready = false;
        input->wait_center = true;
    }
    input->blocked &= buttons;
    buttons &= ~input->blocked;
    unsigned pressed = buttons & ~input->buttons;
    input->buttons = buttons;
    input->shifted = shifted;
    if (shifted) {
        if (pressed & Face1) input->duck_first = !input->duck_first;
        if (pressed & Face2) input->running = !input->running;
        action.use = (buttons & Stick) != 0;
        if (!action.use)
            action.inventory = vr_controls_inventory_step(&input->inventory_ready, hand);
        else input->inventory_ready = false;
        return action;
    }

    if (pressed & Face1) input->duck_toggled = !input->duck_toggled;
    if (pressed & Stick) {
        input->stick_pressed = now;
        input->duck_toggled = false;
    }
    bool stick = (buttons & Stick) != 0;
    bool late = stick && now - input->stick_pressed >= JumpDelayMs;
    action.jump = stick && (!input->duck_first || late);
    action.duck = input->duck_toggled || (stick && (input->duck_first || late));
    action.secondary = (buttons & Face2) != 0;

    if (hand->stick_active && fabsf(hand->stick.x) < .30f && fabsf(hand->stick.y) < .30f)
        input->wait_center = false;
    if (!input->wait_center) action.speed = input->running ? 400 : 240;
    return action;
}

bool vr_controls_backpack_zone(XrVector3f head, XrVector3f forward, XrVector3f hand)
{
    float x = hand.x - head.x, y = hand.y - head.y, z = hand.z - head.z;
    float distance = x*x + y*y + z*z;
    float horizontal = hypotf(x, z), heading = hypotf(forward.x, forward.z);
    return distance <= .40f*.40f && horizontal > .001f && heading > .001f &&
        x*forward.x + z*forward.z < -.5f * horizontal * heading;
}

VrBackpackAction vr_controls_backpack(VrBackpack *state, const VrHand *hand, bool in_zone,
    bool owned, bool active, bool crowbar, uint32_t now)
{
    VrBackpackAction action = {0};
    bool tracking = hand && hand->grip_valid && isfinite(hand->squeeze);
    bool released = !tracking || hand->squeeze <= .55f;
    if (state->held) {
        action.consume_grip = true;
        state->equipped |= crowbar;
        if (released) {
            state->held = false;
            state->restore = state->equipped ? crowbar : owned;
        }
    }
    if (!tracking || !active) {
        state->armed = state->hovered = false;
        return action;
    }
    if (state->restore) {
        if (!owned || (!state->equipped && now-state->selected_at >= 750u)) state->restore = false;
        else if (crowbar) {
            state->restore = false;
            action.command = "lastinv";
        }
        if (action.command) return action;
    }
    bool ready = !state->held && !state->restore && in_zone && owned && !crowbar;
    action.pulse = ready && !state->hovered;
    state->hovered = ready;
    if (released) state->armed = true;
    if (hand->squeeze > .75f && state->armed) {
        state->armed = false;
        if (ready) {
            state->selected_at = now;
            state->held = action.consume_grip = true;
            state->equipped = false;
            action.command = "weapon_crowbar";
            action.pulse = true;
        }
    }
    return action;
}

bool vr_controls_reach_use(VrUseReach *state, bool available, XrVector3f head, XrVector3f grip,
    float boundary)
{
    float distance = hypotf(grip.x - head.x, grip.z - head.z);
    if (!available || !isfinite(distance) || !isfinite(grip.y) || !isfinite(head.y) ||
        !isfinite(boundary) || boundary <= .05f) {
        *state = (VrUseReach){0};
        return false;
    }
    /* Rearm inside the release boundary after loss of tracking or gameplay focus. */
    if (distance < boundary - .05f) {
        state->armed = true;
        state->held = false;
    } else if (state->armed && distance > boundary) {
        state->held = true;
    }
    return state->held;
}

VrSupportAction vr_controls_support_button(VrSupportButton *state, bool available, bool pressed, float squeeze)
{
    if (!available || !isfinite(squeeze)) {
        bool recording = *state == VR_SUPPORT_RECORDING;
        *state = VR_SUPPORT_WAIT_RELEASE;
        return recording ? VR_SUPPORT_VOICE_STOP : VR_SUPPORT_NONE;
    }
    if (!pressed) {
        VrSupportButton before = *state;
        *state = VR_SUPPORT_READY;
        if (before == VR_SUPPORT_RECORDING) return VR_SUPPORT_VOICE_STOP;
        return before == VR_SUPPORT_FLASHLIGHT ? VR_SUPPORT_TOGGLE_LIGHT : VR_SUPPORT_NONE;
    }
    if (*state == VR_SUPPORT_RECORDING && squeeze <= .55f) {
        *state = VR_SUPPORT_WAIT_RELEASE;
        return VR_SUPPORT_VOICE_STOP;
    }
    if (*state == VR_SUPPORT_READY) {
        if (squeeze > .75f) {
            *state = VR_SUPPORT_RECORDING;
            return VR_SUPPORT_VOICE_START;
        }
        *state = VR_SUPPORT_FLASHLIGHT;
    }
    return VR_SUPPORT_NONE;
}
