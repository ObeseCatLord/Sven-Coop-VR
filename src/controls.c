#include "diagnostics.h"
#include "controls.h"
#include "view_axes.h"
#include "xr_proc.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *const action_names[] = {
    "grip_pose", "aim_pose", "trigger", "squeeze", "stick", "stick_click",
    "primary", "secondary", "menu", "bumper", "haptic", "squeeze_click",
    "trigger_click", "trackpad_touch", "pad_position", "pad_click", "keyboard", "scoreboard"
};
static const XrActionType action_types[] = {
    XR_ACTION_TYPE_POSE_INPUT, XR_ACTION_TYPE_POSE_INPUT,
    XR_ACTION_TYPE_FLOAT_INPUT, XR_ACTION_TYPE_FLOAT_INPUT,
    XR_ACTION_TYPE_VECTOR2F_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_VIBRATION_OUTPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_VECTOR2F_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT,
    XR_ACTION_TYPE_BOOLEAN_INPUT, XR_ACTION_TYPE_BOOLEAN_INPUT
};

typedef struct {
    const char *path;
    const char *const *left, *const *right;
    unsigned extension;
    bool core_11;
} Profile;

#define POSES [VR_GRIP] = "/input/grip/pose", [VR_AIM] = "/input/aim/pose"
#define THUMBSTICK [VR_STICK] = "/input/thumbstick", [VR_STICK_CLICK] = "/input/thumbstick/click"
#define HAPTIC [VR_HAPTIC] = "/output/haptic"
#define TRIGGER [VR_TRIGGER] = "/input/trigger/value"
#define TRIGGER_CLICK [VR_TRIGGER_CLICK] = "/input/trigger/click"
#define SQUEEZE [VR_SQUEEZE] = "/input/squeeze/value"
#define GRIP_CLICK [VR_SQUEEZE_CLICK] = "/input/squeeze/click"
#define MENU [VR_MENU] = "/input/menu/click"
#define LEFT_FACES [VR_PRIMARY] = "/input/x/click", [VR_SECONDARY] = "/input/y/click"
#define RIGHT_FACES [VR_PRIMARY] = "/input/a/click", [VR_SECONDARY] = "/input/b/click"
#define TOUCH_BASE POSES, THUMBSTICK, TRIGGER, SQUEEZE, HAPTIC
#define COSMOS_BASE POSES, THUMBSTICK, TRIGGER, TRIGGER_CLICK, GRIP_CLICK, HAPTIC, [VR_BUMPER] = "/input/shoulder/click"
#define ANALOG_WITH_CLICKS TOUCH_BASE, TRIGGER_CLICK, GRIP_CLICK

static const char *const frame_left[VR_ACTION_COUNT] = {
    ANALOG_WITH_CLICKS, [VR_PRIMARY] = "/input/dpad_down/click", [VR_SECONDARY] = "/input/dpad_right/click",
    [VR_MENU] = "/input/view/click", [VR_BUMPER] = "/input/bumper/click",
    [VR_KEYBOARD] = "/input/dpad_up/click", [VR_SCOREBOARD] = "/input/dpad_left/click",
};
static const char *const frame_right[VR_ACTION_COUNT] = {
    ANALOG_WITH_CLICKS, RIGHT_FACES, MENU, [VR_BUMPER] = "/input/bumper/click",
    [VR_KEYBOARD] = "/input/y/click", [VR_SCOREBOARD] = "/input/x/click",
};
static const char *const touch_left[VR_ACTION_COUNT] = {TOUCH_BASE, LEFT_FACES, MENU};
static const char *const touch_right[VR_ACTION_COUNT] = {TOUCH_BASE, RIGHT_FACES};
static const char *const reverb_right[VR_ACTION_COUNT] = {TOUCH_BASE, RIGHT_FACES, MENU};
static const char *const pico_left[VR_ACTION_COUNT] = {ANALOG_WITH_CLICKS, LEFT_FACES, MENU};
static const char *const pico_right[VR_ACTION_COUNT] = {ANALOG_WITH_CLICKS, RIGHT_FACES};
static const char *const pico_neo3_right[VR_ACTION_COUNT] = {ANALOG_WITH_CLICKS, RIGHT_FACES, MENU};
static const char *const pico_g3_bindings[VR_ACTION_COUNT] = {POSES, THUMBSTICK, TRIGGER, TRIGGER_CLICK, MENU};
static const char *const cosmos_left[VR_ACTION_COUNT] = {COSMOS_BASE, LEFT_FACES, MENU};
static const char *const cosmos_right[VR_ACTION_COUNT] = {COSMOS_BASE, RIGHT_FACES};
static const char *const index_bindings[VR_ACTION_COUNT] = {TOUCH_BASE, TRIGGER_CLICK, RIGHT_FACES};
static const char *const wmr_bindings[VR_ACTION_COUNT] = {
    POSES, THUMBSTICK, TRIGGER, GRIP_CLICK, MENU, HAPTIC,
    [VR_PAD_POSITION] = "/input/trackpad", [VR_PAD_CLICK] = "/input/trackpad/click",
};
static const char *const vive_bindings[VR_ACTION_COUNT] = {
    POSES, TRIGGER, TRIGGER_CLICK, GRIP_CLICK, MENU, HAPTIC,
    [VR_STICK] = "/input/trackpad", [VR_TRACKPAD_TOUCH] = "/input/trackpad/touch",
    [VR_PAD_CLICK] = "/input/trackpad/click",
};
static const char *const simple_bindings[VR_ACTION_COUNT] = {
    POSES, MENU, HAPTIC, [VR_TRIGGER_CLICK] = "/input/select/click",
};
static const char *const generic_bindings[VR_ACTION_COUNT] = {
    TOUCH_BASE, [VR_PRIMARY] = "/input/primary/click", [VR_SECONDARY] = "/input/secondary/click",
};

static const Profile profiles[] = {
    {"/interaction_profiles/oculus/touch_controller", touch_left, touch_right, 0, false},
    {"/interaction_profiles/valve/index_controller", index_bindings, index_bindings, 0, false},
    {"/interaction_profiles/microsoft/motion_controller", wmr_bindings, wmr_bindings, 0, false},
    {"/interaction_profiles/htc/vive_controller", vive_bindings, vive_bindings, 0, false},
    {"/interaction_profiles/khr/simple_controller", simple_bindings, simple_bindings, 0, false},
    {SVENVR_FRAME_PROFILE, frame_left, frame_right, VR_PROFILE_FRAME, false},
    {"/interaction_profiles/hp/mixed_reality_controller", touch_left, reverb_right, VR_PROFILE_REVERB, true},
    {"/interaction_profiles/htc/vive_cosmos_controller", cosmos_left, cosmos_right, VR_PROFILE_COSMOS, true},
    {"/interaction_profiles/facebook/touch_controller_pro", touch_left, touch_right, VR_PROFILE_TOUCH_PRO, false},
    {"/interaction_profiles/meta/touch_controller_plus", touch_left, touch_right, VR_PROFILE_TOUCH_PLUS, false},
    {"/interaction_profiles/meta/touch_pro_controller", touch_left, touch_right, 0, true},
    {"/interaction_profiles/meta/touch_plus_controller", touch_left, touch_right, 0, true},
    {"/interaction_profiles/meta/touch_controller_rift_cv1", touch_left, touch_right, 0, true},
    {"/interaction_profiles/meta/touch_controller_quest_1_rift_s", touch_left, touch_right, 0, true},
    {"/interaction_profiles/meta/touch_controller_quest_2", touch_left, touch_right, 0, true},
    {"/interaction_profiles/bytedance/pico_neo3_controller", pico_left, pico_neo3_right, VR_PROFILE_PICO, true},
    {"/interaction_profiles/bytedance/pico4_controller", pico_left, pico_right, VR_PROFILE_PICO, true},
    {"/interaction_profiles/bytedance/pico_g3_controller", pico_g3_bindings, pico_g3_bindings, VR_PROFILE_PICO, true},
    {"/interaction_profiles/bytedance/pico4s_controller", pico_left, pico_right, VR_PROFILE_PICO, false},
    {"/interaction_profiles/bytedance/pico_ultra_controller_bd", pico_left, pico_right, VR_PROFILE_PICO_ULTRA, false},
    {"/interaction_profiles/khr/generic_controller", generic_bindings, generic_bindings, VR_PROFILE_GENERIC, false},
};

static const char *const profile_extensions[VR_PROFILE_EXTENSION_COUNT] = {
    SVENVR_FRAME_EXTENSION, "XR_EXT_hp_mixed_reality_controller",
    "XR_HTC_vive_cosmos_controller_interaction", "XR_FB_touch_controller_pro",
    "XR_META_touch_controller_plus", "XR_BD_controller_interaction", "XR_BD_ultra_controller_interaction",
    "XR_KHR_generic_controller",
};

unsigned vr_controller_extensions(const XrExtensionProperties *properties, uint32_t count)
{
    unsigned enabled = 0;
    for (uint32_t i = 0; i < count; ++i)
        for (unsigned e = 0; e < VR_PROFILE_EXTENSION_COUNT; ++e)
            if (!strcmp(properties[i].extensionName, profile_extensions[e])) enabled |= 1u << e;
    return enabled;
}

unsigned vr_controller_request(unsigned enabled, const char **names)
{
    unsigned count = 0;
    for (unsigned e = 0; e < VR_PROFILE_EXTENSION_COUNT; ++e)
        if (enabled & (1u << e)) names[count++] = profile_extensions[e];
    return count;
}

static const char *const hand_paths[] = {"/user/hand/left", "/user/hand/right"};

static XrResult suggest_supported(XrInstance instance, XrInteractionProfileSuggestedBinding *info,
    XrActionSuggestedBinding bindings[], const char *profile)
{
    enum { PoseBindingCount = 2 * (VR_AIM + 1) };
    uint32_t total = info->countSuggestedBindings, accepted = 0;
    for (uint32_t i = 0; i < total; ++i) {
        /* Each successful suggestion replaces the previous list. Preserve
           the accepted prefix while testing the next binding. */
        bindings[accepted] = bindings[i];
        info->countSuggestedBindings = accepted + 1;
        XrResult result = xrSuggestInteractionProfileBindings(instance, info);
        if (result == XR_SUCCESS) ++accepted;
        else if (result != XR_ERROR_PATH_UNSUPPORTED) return result;
        /* The two aim and grip pairs are first. The adapter can't use any
           controls from this profile if the runtime accepts none of them. */
        if (i + 1 == PoseBindingCount && !accepted) return XR_ERROR_PATH_UNSUPPORTED;
    }
    if (!accepted) return XR_ERROR_PATH_UNSUPPORTED;
    vr_log("SvenVR: retained %u of %u default bindings for %s\n",
        (unsigned)accepted, (unsigned)total, profile);
    return XR_SUCCESS;
}

static XrResult suggest(VrControls *controls, XrInstance instance, const Profile *profile)
{
    XrActionSuggestedBinding bindings[2 * VR_ACTION_COUNT];
    XrInteractionProfileSuggestedBinding info = {.type = XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    XrResult result = xrStringToPath(instance, profile->path, &info.interactionProfile);
    if (XR_FAILED(result)) return result;
    if (profile->left == vive_bindings) controls->vive_profile = info.interactionProfile;
    if (profile->left == pico_g3_bindings) controls->pico_g3_profile = info.interactionProfile;
    for (unsigned action = 0; action < VR_ACTION_COUNT; ++action) {
        for (unsigned hand = 0; hand < 2; ++hand) {
            const char *const *paths = hand == 0 ? profile->left : profile->right;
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
    result = xrSuggestInteractionProfileBindings(instance, &info);
    if (result == XR_ERROR_PATH_UNSUPPORTED)
        return suggest_supported(instance, &info, bindings, profile->path);
    return result;
}

XrResult vr_controls_create(VrControls *controls, XrInstance instance, unsigned extensions, bool core_11)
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
    for (unsigned i = 0; i < sizeof(profiles)/sizeof(*profiles); ++i) {
        const Profile *profile = &profiles[i];
        if ((profile->extension && (extensions & profile->extension)) ||
            (profile->core_11 ? core_11 : !profile->extension)) {
            result = suggest(controls, instance, profile);
            if (vr_xr_session_lost(result)) return result;
            if (XR_FAILED(result))
                vr_log("SvenVR: controller bindings declined for %s (%d)\n", profile->path, (int)result);
        }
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
        if (result != XR_SUCCESS) return result;
        info.action = controls->actions[VR_AIM];
        result = xrCreateActionSpace(session, &info, &controls->aim[hand]);
        if (result != XR_SUCCESS) return result;
    }
    XrSessionActionSetsAttachInfo attach = {.type = XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO,
        .countActionSets = 1, .actionSets = &controls->set};
    return xrAttachSessionActionSets(session, &attach);
}

/* Unavailable actions only affect their own controls. A lost runtime invalidates the frame. */
static bool input_ok(XrResult result, XrResult *loss)
{
    if (loss && vr_xr_session_lost(result)) *loss = result;
    return result == XR_SUCCESS;
}

static bool locate_hand(XrSpace source, XrSpace base, XrTime time, XrPosef *out,
    VrHand *grip_sample, XrResult *loss)
{
    XrSpaceVelocity velocity = {.type = XR_TYPE_SPACE_VELOCITY};
    XrSpaceLocation location = {.type = XR_TYPE_SPACE_LOCATION, .next = grip_sample ? &velocity : NULL};
    XrSpaceLocationFlags required = XR_SPACE_LOCATION_POSITION_VALID_BIT |
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    if (grip_sample) required |= XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    if (!input_ok(xrLocateSpace(source, base, time, &location), loss) ||
        (location.locationFlags & required) != required) return false;
    XrPosef sample = location.pose;
    float norm = hypotf(hypotf(sample.orientation.x, sample.orientation.y),
        hypotf(sample.orientation.z, sample.orientation.w));
    if (!isfinite(norm) || fabsf(norm - 1) > .01f || !isfinite(sample.position.x) ||
        !isfinite(sample.position.y) || !isfinite(sample.position.z))
        return false;
    sample.orientation.x /= norm;
    sample.orientation.y /= norm;
    sample.orientation.z /= norm;
    sample.orientation.w /= norm;
    if (grip_sample && (velocity.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT) &&
        isfinite(velocity.linearVelocity.x) && isfinite(velocity.linearVelocity.y) &&
        isfinite(velocity.linearVelocity.z)) {
        grip_sample->grip_velocity = velocity.linearVelocity;
        grip_sample->grip_velocity_valid = true;
    }
    *out = sample;
    return true;
}

bool vr_controls_locate_aim(XrSpace aim, XrSpace base, XrTime time, XrPosef *out)
{
    return locate_hand(aim, base, time, out, NULL, NULL);
}

static bool pose(const VrControls *controls, XrSession session, unsigned hand, VrAction action,
    XrSpace base, XrTime time, XrPosef *out, VrHand *grip_sample, XrResult *loss)
{
    if (*loss != XR_SUCCESS) return false;
    XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
        .action = controls->actions[action], .subactionPath = controls->hands[hand]};
    XrActionStatePose state = {.type = XR_TYPE_ACTION_STATE_POSE};
    if (!input_ok(xrGetActionStatePose(session, &info, &state), loss) || !state.isActive)
        return false;
    XrSpace source = action == VR_GRIP ? controls->grip[hand] : controls->aim[hand];
    return locate_hand(source, base, time, out, grip_sample, loss);
}

static XrActionStateBoolean button_state(const VrControls *controls, XrSession session,
                                        unsigned hand, VrAction action, XrResult *loss)
{
    if (*loss != XR_SUCCESS) return (XrActionStateBoolean){0};
    XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
        .action = controls->actions[action], .subactionPath = controls->hands[hand]};
    XrActionStateBoolean value = {.type = XR_TYPE_ACTION_STATE_BOOLEAN};
    if (!input_ok(xrGetActionStateBoolean(session, &info, &value), loss))
        return (XrActionStateBoolean){0};
    return value;
}

static bool button(VrControls *controls, XrSession session, unsigned hand, VrAction action, VrHand *out, XrResult *loss)
{
    XrActionStateBoolean state = button_state(controls, session, hand, action, loss);
    uint32_t bit = 1u << action;
    if (!state.isActive) {
        controls->release_pending[hand] |= bit;
        return false;
    }
    if (!state.currentState)
        controls->release_pending[hand] &= ~bit;
    if (controls->release_pending[hand] & bit) return false;
    out->buttons_ready |= bit;
    return state.currentState;
}

static float rearm_analog(VrControls *controls, unsigned hand, VrAction action, float value)
{
    uint32_t bit = 1u << action;
    if (!(value >= 0 && value <= 1)) {
        controls->release_pending[hand] |= bit;
        return NAN;
    }
    if (!(controls->release_pending[hand] & bit)) return value;
    if (value >= .25f) return NAN;
    controls->release_pending[hand] &= ~bit;
    return value;
}

static float analog_or_click(VrControls *controls, XrSession session, unsigned hand,
    VrAction analog_action, VrAction click_action, XrResult *loss)
{
    if (*loss != XR_SUCCESS) return NAN;
    XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
        .action = controls->actions[analog_action], .subactionPath = controls->hands[hand]};
    XrActionStateFloat analog = {.type = XR_TYPE_ACTION_STATE_FLOAT};
    bool use_analog = input_ok(xrGetActionStateFloat(session, &info, &analog), loss) && analog.isActive;
    uint32_t bit = 1u << analog_action;
    uint32_t source = use_analog ? bit : 0;
    /* Neither a held reading nor a neutral one from the new source is
       a physical edge on the old input. Invalidate the handoff sample. */
    bool source_changed = (controls->sampled_analog[hand] & bit) &&
        (controls->analog_sources[hand] & bit) != source;
    controls->sampled_analog[hand] |= bit;
    controls->analog_sources[hand] = (controls->analog_sources[hand] & ~bit) | source;
    float value = analog.currentState;
    if (!use_analog) {
        XrActionStateBoolean click = button_state(controls, session, hand, click_action, loss);
        value = click.isActive ? (float)click.currentState : NAN;
    }
    return rearm_analog(controls, hand, analog_action, source_changed ? NAN : value);
}

static void clear_hand(VrControls *controls, unsigned hand)
{
    controls->pad_button[hand] = VR_PAD_NONE;
    controls->pad_held[hand] = true;
    controls->pad_gripped[hand] = false;
    controls->release_pending[hand] = (1u << VR_ACTION_COUNT) - 1;
}

void vr_controls_clear_input(VrControls *controls)
{
    for (unsigned hand = 0; hand < 2; ++hand) clear_hand(controls, hand);
}

static XrHapticActionInfo haptic_action(const VrControls *controls, unsigned hand)
{
    return (XrHapticActionInfo){.type = XR_TYPE_HAPTIC_ACTION_INFO,
        .action = controls->actions[VR_HAPTIC], .subactionPath = controls->hands[hand]};
}

static XrResult stop_haptic(VrControls *controls, XrSession session, unsigned hand)
{
    if (!controls->haptics[hand].duration) return XR_SUCCESS;
    controls->haptics[hand] = (VrActiveHaptic){0};
    XrHapticActionInfo action = haptic_action(controls, hand);
    return xrStopHapticFeedback(session, &action);
}

static XrResult refresh_profiles(VrControls *controls, XrSession session, unsigned pending, unsigned *changed)
{
    *changed = 0;
    for (unsigned hand = 0; hand < 2; ++hand) {
        unsigned bit = 1u << hand;
        if (!(pending & bit)) continue;
        XrInteractionProfileState state = {.type = XR_TYPE_INTERACTION_PROFILE_STATE};
        XrResult result = xrGetCurrentInteractionProfile(session, controls->hands[hand], &state);
        if (vr_xr_session_lost(result)) {
            vr_controls_clear_input(controls);
            return result;
        }
        if (result != XR_SUCCESS) {
            controls->profile_pending |= bit;
        } else {
            controls->profile_pending &= ~bit;
            if (state.interactionProfile == controls->profiles[hand]) continue;
            controls->profiles[hand] = state.interactionProfile;
            *changed |= bit;
        }
        /* The active pulse belongs to the previous mapping, even when poses remain tracked. */
        clear_hand(controls, hand);
        result = stop_haptic(controls, session, hand);
        if (vr_xr_session_lost(result)) {
            vr_controls_clear_input(controls);
            return result;
        }
    }
    return XR_SUCCESS;
}

XrResult vr_controls_update_profiles(VrControls *controls, XrSession session, unsigned *changed)
{
    return refresh_profiles(controls, session, 3, changed);
}

static VrPadButton pad_click(XrVector2f position, bool separate_stick)
{
    float x = fabsf(position.x), y = fabsf(position.y);
    if (x < .35f && y < .35f) return separate_stick ? VR_PAD_PRIMARY : VR_PAD_STICK;
    if (x > y) return position.x < 0 ? VR_PAD_LEFT : VR_PAD_RIGHT;
    return position.y > 0 ? VR_PAD_PRIMARY : VR_PAD_SECONDARY;
}

XrResult vr_controls_read(VrControls *controls, XrSession session, XrSpace space,
                      XrTime time, VrHand hands[2])
{
    XrActiveActionSet active = {controls->set, XR_NULL_PATH};
    XrActionsSyncInfo sync = {.type = XR_TYPE_ACTIONS_SYNC_INFO,
        .countActiveActionSets = 1, .activeActionSets = &active};
    memset(hands, 0, sizeof(*hands) * 2);
    XrResult status = xrSyncActions(session, &sync);
    if (status == XR_SUCCESS && controls->profile_pending) {
        unsigned changed;
        status = refresh_profiles(controls, session, controls->profile_pending, &changed);
    }
    for (unsigned hand = 0; hand < 2 && status == XR_SUCCESS; ++hand) {
        VrHand *out = &hands[hand];
        out->grip_valid = pose(controls, session, hand, VR_GRIP, space, time, &out->grip, out, &status);
        out->aim_valid = pose(controls, session, hand, VR_AIM, space, time, &out->aim, NULL, &status);
        if (!out->grip_valid && !out->aim_valid) {
            /* A runtime can keep its buttons active after losing both tracked poses. */
            clear_hand(controls, hand);
            out->trigger = out->squeeze = NAN;
            continue;
        }
        if (controls->profile_pending & (1u << hand)) {
            /* Poses can still be tracked, but the stale profile cannot classify the inputs. */
            out->trigger = out->squeeze = NAN;
            continue;
        }
        XrActionStateGetInfo info = {.type = XR_TYPE_ACTION_STATE_GET_INFO,
            .action = controls->actions[VR_STICK], .subactionPath = controls->hands[hand]};
        XrActionStateVector2f stick = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
        XrActionStateBoolean touch_state = button_state(controls, session, hand, VR_TRACKPAD_TOUCH, &status);
        bool has_stick = status == XR_SUCCESS &&
            input_ok(xrGetActionStateVector2f(session, &info, &stick), &status) &&
            stick.isActive && isfinite(stick.currentState.x) && isfinite(stick.currentState.y);
        out->stick_is_trackpad = touch_state.isActive ||
            (controls->vive_profile && controls->profiles[hand] == controls->vive_profile);
        bool lost_touch = out->stick_is_trackpad && !touch_state.isActive;
        bool untouched = touch_state.isActive && !touch_state.currentState;
        /* An inactive axis cannot show that a held control has returned to neutral.
         * Lifting a thumb from a trackpad counts as neutral even if it retains its last position. */
        const uint32_t stick_bit = 1u << VR_STICK;
        if (lost_touch)
            controls->release_pending[hand] |= stick_bit;
        else if (untouched || (has_stick && fabsf(stick.currentState.x) < .25f && fabsf(stick.currentState.y) < .25f))
            controls->release_pending[hand] &= ~stick_bit;
        else if (!has_stick)
            controls->release_pending[hand] |= stick_bit;
        if (has_stick && !(controls->release_pending[hand] & stick_bit)) {
            out->stick_active = true;
            if (!untouched) out->stick = stick.currentState;
        }
        out->trigger = analog_or_click(controls, session, hand, VR_TRIGGER, VR_TRIGGER_CLICK, &status);
        out->squeeze = analog_or_click(controls, session, hand, VR_SQUEEZE, VR_SQUEEZE_CLICK, &status);
        out->stick_click = button(controls, session, hand, VR_STICK_CLICK, out, &status);
        out->primary = button(controls, session, hand, VR_PRIMARY, out, &status);
        out->secondary = button(controls, session, hand, VR_SECONDARY, out, &status);
        out->menu = button(controls, session, hand, VR_MENU, out, &status);
        out->bumper = button(controls, session, hand, VR_BUMPER, out, &status);
        out->keyboard = button(controls, session, hand, VR_KEYBOARD, out, &status);
        out->scoreboard = button(controls, session, hand, VR_SCOREBOARD, out, &status);
        XrActionStateBoolean pad_state = button_state(controls, session, hand, VR_PAD_CLICK, &status);
        bool pad_down = pad_state.isActive && pad_state.currentState;
        info.action = controls->actions[VR_PAD_POSITION];
        XrActionStateVector2f pad = {.type = XR_TYPE_ACTION_STATE_VECTOR2F};
        bool separate = pad_state.isActive &&
            input_ok(xrGetActionStateVector2f(session, &info, &pad), &status) && pad.isActive;
        /* Only the Vive bindings share the trackpad and movement axes. A missing
         * separate trackpad position does not turn a thumbstick into a trackpad. */
        bool shared_pad = !separate && out->stick_is_trackpad;
        if (pad_down) {
            XrVector2f position = {NAN, NAN};
            if (separate) position = pad.currentState;
            else if (shared_pad && untouched) position = (XrVector2f){0};
            else if (shared_pad && has_stick && !lost_touch) position = stick.currentState;
            if (!isfinite(position.x) || !isfinite(position.y)) {
                controls->pad_button[hand] = VR_PAD_NONE;
                controls->pad_gripped[hand] = false;
            } else if (!controls->pad_held[hand]) {
                controls->pad_button[hand] = pad_click(position, separate);
                controls->pad_gripped[hand] = out->grip_valid && out->squeeze > .75f;
            }
            VrPadButton binding = controls->pad_button[hand];
            out->stick_click |= binding == VR_PAD_STICK;
            out->primary |= binding == VR_PAD_PRIMARY;
            out->secondary |= binding == VR_PAD_SECONDARY;
            out->pad_left = binding == VR_PAD_LEFT && shared_pad;
            out->pad_right = binding == VR_PAD_RIGHT && shared_pad;
            out->pad_gripped = (out->pad_left || out->pad_right) && controls->pad_gripped[hand];
            out->bumper |= binding == VR_PAD_LEFT || binding == VR_PAD_RIGHT;
            if (shared_pad) out->stick = (XrVector2f){0};
        } else controls->pad_button[hand] = VR_PAD_NONE;
        if (pad_state.isActive && (!pad_down || controls->pad_button[hand] != VR_PAD_NONE)) {
            out->buttons_ready |= (1u << VR_PAD_CLICK) | (1u << VR_PRIMARY) |
                (1u << VR_SECONDARY) | (1u << VR_BUMPER);
            if (shared_pad) out->buttons_ready |= 1u << VR_STICK_CLICK;
        }
        controls->pad_held[hand] = !pad_state.isActive || pad_down;
    }
    if (status != XR_SUCCESS) {
        vr_controls_clear_input(controls);
        memset(hands, 0, sizeof(*hands) * 2);
        for (unsigned hand = 0; hand < 2; ++hand)
            hands[hand].trigger = hands[hand].squeeze = NAN;
    }
    return status;
}


typedef struct { unsigned ms; float amplitude; } HapticPulse;

void vr_controls_update_haptics(VrControls *controls, XrSession session, const VrHand hands[2],
    bool focused, bool gameplay, uint32_t now)
{
    if (!focused || !gameplay) controls->geiger_pulsed = false;
    for (unsigned hand = 0; hand < 2; ++hand) {
        VrActiveHaptic *active = &controls->haptics[hand];
        if (now - active->started >= active->duration || !focused) {
            /* OpenXR owns haptic output while the session lacks focus. */
            *active = (VrActiveHaptic){0};
        } else if ((!hands[hand].aim_valid && !hands[hand].grip_valid) ||
                   (active->kind != VrHapticUi && !gameplay)) {
            stop_haptic(controls, session, hand);
        }
    }
}

static HapticPulse geiger_haptics(VrControls *controls, VrHand hand, unsigned range, uint32_t now)
{
    /* Lambda1VR's strength bands and pulse duration. Use a bounded cadence,
       independent of the stock Geiger sound's random timing. */
    static const struct { unsigned distance, strength; } bands[] = {
        {50, 95}, {75, 90}, {100, 80}, {150, 60}, {200, 40},
        {300, 28}, {500, 8}, {600, 4}, {800, 2},
    };
    if (!range || range > 800 || (!hand.aim_valid && !hand.grip_valid)) {
        controls->geiger_pulsed = false;
        return (HapticPulse){0};
    }
    unsigned band = 0;
    while (range > bands[band].distance) ++band;
    unsigned strength = bands[band].strength;
    unsigned interval = 100 + (95 - strength) * 8;
    if (controls->geiger_pulsed && now - controls->geiger_at < interval) return (HapticPulse){0};
    controls->geiger_at = now;
    controls->geiger_pulsed = true;
    return (HapticPulse){50, strength / 100.0f};
}

static void apply_haptic(VrControls *controls, XrSession session, unsigned hand, HapticPulse cue,
    VrHapticKind kind, uint32_t now)
{
    if (!controls->actions[VR_HAPTIC] || !controls->hands[hand] ||
        (controls->profile_pending & (1u << hand)) || !cue.ms || cue.amplitude <= 0)
        return;
    VrActiveHaptic *active = &controls->haptics[hand];
    unsigned elapsed = now - active->started;
    if (elapsed < active->duration &&
        (active->amplitude > cue.amplitude ||
         (active->amplitude == cue.amplitude && active->duration - elapsed >=
            (kind == VrHapticGaussCharge ? cue.ms / 2 : cue.ms))))
        return;
    XrHapticActionInfo action = haptic_action(controls, hand);
    XrHapticVibration pulse = {.type = XR_TYPE_HAPTIC_VIBRATION,
        .duration = (XrDuration)cue.ms * 1000000, .frequency = XR_FREQUENCY_UNSPECIFIED,
        .amplitude = cue.amplitude};
    if (xrApplyHapticFeedback(session, &action, (const XrHapticBaseHeader *)&pulse) == XR_SUCCESS)
        *active = (VrActiveHaptic){now, cue.ms, cue.amplitude, kind};
}

void vr_controls_pulse(VrControls *controls, XrSession session, unsigned hand, uint32_t now)
{
    apply_haptic(controls, session, hand, (HapticPulse){18, .25f}, VrHapticUi, now);
}

static void damage_haptics(float intensity[2], const float origin[3], const float listener[3], float yaw)
{
    if ((!origin[0] && !origin[1] && !origin[2]) || !isfinite(yaw)) return;
    float x = origin[0] - listener[0], y = origin[1] - listener[1], z = origin[2] - listener[2];
    float distance = sqrtf(x*x + y*y + z*z);
    if (!isfinite(distance)) return;

    /* Match Lambda1VR's near-field pulse and directional dead zone. */
    if (distance <= 50) {
        intensity[0] = intensity[1] = 1;
        return;
    }
    float forward = fabsf((x*cosf(yaw) + y*sinf(yaw))/distance);
    float right = (x*sinf(yaw) - y*cosf(yaw))/distance;
    float both = forward > .3f ? forward : 0;
    intensity[0] = fminf(1, hypotf(both, right < -.3f ? right : 0));
    intensity[1] = fminf(1, hypotf(both, right > .3f ? right : 0));
}

void vr_controls_gameplay_haptics(VrControls *controls, XrSession session, const VrHand hands[2],
    unsigned dominant, bool braced, const VrGameplayFeedback *feedback, const float listener[3], float yaw, uint32_t now)
{
    /* The weapon pulse profiles come from Lambda1VR. */
    static const struct { HapticPulse primary, support; } shots[] = {
        [VrShotNone] = {{0, 0}, {0, 0}},
        [VrShotLight] = {{120, .4f}, {0, 0}},
        [VrShotGauss] = {{120, .5f}, {0, 0}},
        [VrShotAutomatic] = {{60, .75f}, {60, .5f}},
        [VrShotHeavy] = {{120, .8f}, {0, 0}},
        [VrShotShotgun] = {{120, .9f}, {120, .75f}},
    };
    HapticPulse pulse[2] = {0};
    pulse[dominant] = shots[feedback->shot].primary;
    if (braced) pulse[1 - dominant] = shots[feedback->shot].support;
    if (feedback->damage) {
        float intensity[2] = {0};
        damage_haptics(intensity, feedback->damage_origin, listener, yaw);
        unsigned ms = feedback->damage > 62 ? 500 : feedback->damage * 8;
        for (unsigned hand = 0; hand < 2; ++hand)
            if (intensity[hand] > pulse[hand].amplitude ||
                (intensity[hand] == pulse[hand].amplitude && ms > pulse[hand].ms))
                pulse[hand] = (HapticPulse){ms, intensity[hand]};
    }
    unsigned range = controls->profile_pending & (1u << dominant) ? 0 : feedback->geiger_range;
    HapticPulse geiger = geiger_haptics(controls, hands[dominant], range, now);
    if (!pulse[dominant].ms) pulse[dominant] = geiger;
    for (unsigned hand = 0; hand < 2; ++hand) {
        bool charge = hand == dominant && feedback->gauss_charging;
        if (!charge && controls->haptics[hand].kind == VrHapticGaussCharge)
            stop_haptic(controls, session, hand);
        if (!hands[hand].aim_valid && !hands[hand].grip_valid) continue;
        VrHapticKind kind = VrHapticGameplay;
        if (charge && pulse[hand].amplitude < .5f) {
            /* Renew before expiry so the charge feels continuous. The runtime
               still has a short deadline if rendering or tracking stops. */
            pulse[hand] = (HapticPulse){100, .5f};
            kind = VrHapticGaussCharge;
        }
        apply_haptic(controls, session, hand, pulse[hand], kind, now);
    }
}

VrControlLayout vr_controls_layout(const char *name)
{
    if (name && !strcmp(name, "alt")) return VR_LAYOUT_ALT;
    if (name && !strcmp(name, "alt2")) return VR_LAYOUT_ALT2;
    if (name && !strcmp(name, "one-hand")) return VR_LAYOUT_ONE_HAND;
    return VR_LAYOUT_DEFAULT;
}

VrHandRoles vr_controls_roles(VrControlLayout layout, unsigned dominant, bool swap_jump_duck)
{
    unsigned support = 1 - dominant;
    VrHandRoles roles = {.walk = support, .turn = dominant, .jump = dominant, .duck = support, .light = support};
    switch (layout) {
    case VR_LAYOUT_ALT:
        roles.duck = dominant;
        roles.jump_second = roles.light_first = true;
        break;
    case VR_LAYOUT_ALT2:
        roles.walk = roles.light = dominant;
        roles.turn = roles.jump = roles.duck = support;
        roles.jump_second = roles.light_first = true;
        break;
    case VR_LAYOUT_ONE_HAND:
        return (VrHandRoles){.walk = dominant, .turn = dominant, .jump = dominant, .duck = dominant, .light = dominant};
    default:
        break;
    }
    if (swap_jump_duck) {
        unsigned jump = roles.jump;
        roles.jump = roles.duck;
        roles.duck = jump;
        /* Every two-hand layout uses Primary for crouch before swapping. */
        roles.duck_second = roles.jump_second;
        roles.jump_second = false;
    }
    return roles;
}

VrMovementButtons vr_controls_movement_buttons(VrHandRoles roles, const VrHand hands[2])
{
    const VrHand *jump = &hands[roles.jump];
    const VrHand *duck = &hands[roles.duck];
    return (VrMovementButtons){
        .jump = vr_hand_has_pose(jump) && (roles.jump_second ? jump->secondary : jump->primary),
        .duck = vr_hand_has_pose(duck) && (roles.duck_second ? duck->secondary : duck->primary),
    };
}

VrChooserActions vr_controls_chooser(VrWeaponChooser *state, bool available, bool held, float horizontal)
{
    VrChooserActions action = {.blocks_turn = true};
    bool neutral = fabsf(horizontal) < .25f;
    if (!available) {
        bool ready = !state->choosing && (state->stick_ready || neutral);
        *state = (VrWeaponChooser){.stick_ready = ready};
        action.blocks_turn = !ready;
        return action;
    }

    if (!held) {
        action.confirm = state->choosing;
        if (state->choosing) state->stick_ready = false;
        state->armed = true;
        state->choosing = false;
        if (neutral) state->stick_ready = true;
        action.blocks_turn = !state->stick_ready;
        return action;
    }
    if (!state->armed) return action;
    if (!state->choosing) {
        state->choosing = true;
        state->stick_ready = neutral;
        action.inventory = "invprev";
    } else if (neutral) {
        state->stick_ready = true;
    } else if (state->stick_ready && fabsf(horizontal) > .55f) {
        state->stick_ready = false;
        action.inventory = horizontal > 0 ? "invprev" : "invnext";
    }
    return action;
}

XrVector3f vr_tracking_rotate(XrQuaternionf q, XrVector3f p)
{
    XrVector3f t = {2*(q.y*p.z-q.z*p.y), 2*(q.z*p.x-q.x*p.z), 2*(q.x*p.y-q.y*p.x)};
    return (XrVector3f){p.x+q.w*t.x+q.y*t.z-q.z*t.y,
                       p.y+q.w*t.y+q.z*t.x-q.x*t.z,
                       p.z+q.w*t.z+q.x*t.y-q.y*t.x};
}

static bool tracking_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float heading_min, float angles[3])
{
    float q_length = hypotf(hypotf(aim.x, aim.y), hypotf(aim.z, aim.w));
    if (!isfinite(q_length) || fabsf(q_length - 1) > .01f || !isfinite(body_yaw))
        return false;

    XrVector3f look = brace ? *brace : vr_tracking_rotate(aim, (XrVector3f){0, 0, -1});
    XrVector3f right = vr_tracking_rotate(aim, (XrVector3f){1, 0, 0});
    float horizontal = hypotf(look.x, look.z);
    float length = hypotf(horizontal, look.y);
    if (!isfinite(length) || length < .001f) return false;
    float yaw = horizontal > heading_min ? atan2f(-look.x, -look.z) : atan2f(-right.z, right.x);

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

bool vr_controls_aim_angles(XrQuaternionf aim, const XrVector3f *brace,
    float body_yaw, float angles[3])
{
    return tracking_angles(aim, brace, body_yaw, .0001f, angles);
}

bool vr_controls_heading_angles(XrQuaternionf orientation, float angles[3])
{
    /* Use the right axis within about six degrees of vertical. The projected
       forward direction becomes unstable there and can reverse at the pole. */
    return tracking_angles(orientation, NULL, 0, .10f, angles);
}

void vr_controls_camera_punch(float punch[3], bool enabled, const float predicted[3], const float event[3])
{
    for (unsigned axis = 0; axis < 3; ++axis) {
        punch[axis] = 0;
        if (enabled) {
            float angle = predicted[axis] + event[axis];
            if (isfinite(angle)) punch[axis] = angle;
        }
    }
}

bool vr_controls_eye_angles(XrQuaternionf orientation, float body_yaw, const float punch[3], float angles[3])
{
    if (!vr_controls_aim_angles(orientation, NULL, body_yaw, angles))
        return false;
    for (unsigned axis = 0; axis < 3; ++axis)
        angles[axis] += punch[axis];
    return true;
}

bool vr_controls_weapon_angles(XrQuaternionf aim, const XrVector3f *brace, float pitch_adjust,
    float angles[3])
{
    if (!isfinite(pitch_adjust) || !vr_controls_aim_angles(aim, brace, 0, angles))
        return false;
    if (pitch_adjust != 0)
        angles[0] = fmaxf(-89, fminf(89, angles[0] + pitch_adjust));
    return true;
}

void vr_controls_mount_viewmodel(float origin[3], float model_angles[3], const float shot_angles[3],
    const float offset_cm[3], bool left_handed)
{
    const float radians = .0174532925199433f;
    const float units_per_centimeter = .4f;
    float right[3], up[3], forward[3];
    vr_world_view_axes(shot_angles[0]*radians, shot_angles[1]*radians, shot_angles[2]*radians,
        right, up, forward);
    float side = left_handed ? -offset_cm[1] : offset_cm[1];
    for (unsigned i = 0; i < 3; ++i)
        origin[i] += units_per_centimeter*(offset_cm[0]*forward[i] + side*right[i] + offset_cm[2]*up[i]);

    /* Studio model setup flips entity pitch before building its matrix. */
    model_angles[0] = -shot_angles[0];
    model_angles[1] = shot_angles[1];
    model_angles[2] = shot_angles[2];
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
    if (!dominant->aim_valid || !support->aim_valid || !dominant->grip_valid ||
        !support->grip_valid || !isfinite(support->squeeze)) {
        /* Tracking recovery requires a fresh squeeze. */
        *brace = (VrAimBrace){.grip_down = true};
        return false;
    }
    XrVector3f direction = {
        support->grip.position.x - dominant->grip.position.x,
        support->grip.position.y - dominant->grip.position.y,
        support->grip.position.z - dominant->grip.position.z,
    };
    float horizontal_sq = direction.x * direction.x + direction.z * direction.z;
    float distance_sq = horizontal_sq + direction.y * direction.y;
    const float max_brace_sq = .50f * .50f;
    bool down = support->squeeze > (brace->grip_down ? .55f : .75f);
    if (!down) brace->engaged = false;
    else if (!brace->grip_down) brace->engaged = distance_sq < max_brace_sq;
    brace->grip_down = down;
    /* Lambda1VR-PC uses two-handed aim only while both hands are in range. */
    if (!brace->engaged || !(distance_sq > .15f * .15f && distance_sq < max_brace_sq &&
                            horizontal_sq > .000001f))
        return false;
    *aim = direction;
    return true;
}

VrWeaponActions vr_controls_weapon(VrWeaponInput *input, const VrHand *hand,
    bool trigger_consumed, uint32_t now, uint32_t reload_window_ms)
{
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

enum { InventoryIdleMs = 4000 };

const char *vr_controls_inventory_step(VrInventoryStick *input, const VrHand *hand,
    uint32_t now, uint32_t hold_ms, bool up_next)
{
    if (!hand || !hand->aim_valid || !hand->stick_active ||
        !isfinite(hand->stick.x) || !isfinite(hand->stick.y)) {
        *input = (VrInventoryStick){0};
        return NULL;
    }
    float x = fabsf(hand->stick.x), y = fabsf(hand->stick.y);
    if (x < .30f && y < .30f) input->ready = true;
    /* Lambda1VR-PC waits for a deliberate vertical hold to open the chooser. */
    bool choose = hold_ms ? y > .85f && y > 2.f*x : x < .55f && y > .60f;
    if (!choose) input->direction = 0;
    if (!input->ready || !choose) return NULL;
    int direction = hand->stick.y > 0 ? 1 : -1;
    if (direction != input->direction) {
        input->direction = direction;
        input->held_since = now;
    }
    if ((!input->stepped || now - input->last_step >= InventoryIdleMs) &&
        now - input->held_since < hold_ms)
        return NULL;
    input->last_step = now;
    input->ready = false;
    input->stepped = true;
    bool next = (direction > 0) == up_next;
    return next ? "invnext" : "invprev";
}

bool vr_controls_inventory_confirm(VrInventorySelection *selection, float trigger, uint32_t now)
{
    if (!selection->pending) return false;
    if (!isfinite(trigger) || now - selection->last_step >= InventoryIdleMs) {
        selection->pending = false;
        return false;
    }
    if (trigger <= .45f) selection->trigger_ready = true;
    if (!selection->trigger_ready || trigger <= .55f) return false;
    selection->pending = false;
    return true;
}

VrOneHandActions vr_controls_one_hand(VrOneHandInput *input, const VrHand *hand,
    bool shifted, uint32_t now)
{
    enum { Face1 = 1, Face2 = 2, Stick = 4, JumpDelayMs = 250 };
    VrOneHandActions action = {0};
    if (!hand || !hand->aim_valid) {
        input->buttons = 0;
        input->blocked = Face1 | Face2 | Stick;
        input->shifted = input->duck_toggled = false;
        input->duck_pending = false;
        input->inventory = (VrInventoryStick){0};
        input->extra_ready = input->stick_voice = false;
        input->wait_center = true;
        return action;
    }

    unsigned buttons = (hand->primary ? Face1 : 0) | (hand->secondary ? Face2 : 0) |
        (hand->stick_click ? Stick : 0);
    if (shifted != input->shifted) {
        /* Require another press before a held button can change jobs. */
        input->blocked |= input->buttons;
        input->inventory = (VrInventoryStick){0};
        input->wait_center = true;
        input->duck_pending = false;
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
            action.inventory = vr_controls_inventory_step(&input->inventory, hand, now, 0, false);
        else input->inventory = (VrInventoryStick){0};
        /* Horizontal shifted stick gestures provide the support controls on
           controllers without a bumper. Leave Vive pad clicks authoritative. */
        bool extra = !buttons && hand->stick_active && !hand->stick_is_trackpad &&
            !hand->bumper && hand->trigger <= .45f && isfinite(hand->stick.x) && fabsf(hand->stick.y) < .40f;
        if (!extra || action.inventory) input->extra_ready = false;
        else if (fabsf(hand->stick.x) < .30f && fabsf(hand->stick.y) < .30f) input->extra_ready = true;
        if (!extra || hand->stick.x >= -.30f) input->stick_voice = false;
        if (input->extra_ready && fabsf(hand->stick.x) > .70f) {
            input->extra_ready = false;
            input->inventory = (VrInventoryStick){0};
            input->stick_voice = hand->stick.x < 0;
            action.flashlight = !input->stick_voice;
        }
        action.voice = input->stick_voice;
        action.voice_available = extra;
        return action;
    }
    input->extra_ready = input->stick_voice = false;

    /* Lambda1VR commits crouch on release. A press may still become a menu
     * chord, and missing action state cannot stand in for a genuine release. */
    bool stick = (buttons & Stick) != 0;
    if (stick || !vr_hand_button_ready(hand, VR_PRIMARY)) {
        input->duck_pending = false;
    } else if (pressed & Face1) {
        input->duck_pending = true;
    } else if (input->duck_pending && !(buttons & Face1)) {
        input->duck_toggled = !input->duck_toggled;
        input->duck_pending = false;
    }
    if (pressed & Stick) {
        input->stick_pressed = now;
        input->duck_toggled = false;
    }
    bool late = stick && now - input->stick_pressed >= JumpDelayMs;
    action.jump = stick && (!input->duck_first || late);
    action.duck = input->duck_toggled || (stick && (input->duck_first || late));
    action.secondary = (buttons & Face2) != 0;

    if (hand->stick_active && fabsf(hand->stick.x) < .30f && fabsf(hand->stick.y) < .30f)
        input->wait_center = false;
    if (!input->wait_center) action.speed = input->running ? 400 : 240;
    return action;
}

VrWandAction vr_controls_wand_shortcut(VrWandShortcut *state, const VrHand *hand, uint32_t now)
{
    enum { HoldForKeyboardMs = 550 };
    if (!hand || !hand->grip_valid || !hand->aim_valid || !vr_hand_button_ready(hand, VR_PAD_CLICK)) {
        *state = (VrWandShortcut){.held = true};
        return VR_WAND_NO_SHORTCUT;
    }
    if (!hand->pad_right) {
        VrWandAction action = state->pending ? (now - state->started >= HoldForKeyboardMs ?
            VR_WAND_KEYBOARD : VR_WAND_MENU) : VR_WAND_NO_SHORTCUT;
        *state = (VrWandShortcut){0};
        return action;
    }
    if (!(hand->squeeze > .55f)) state->pending = false;
    if (!state->held) {
        state->held = true;
        state->pending = hand->pad_gripped && hand->squeeze > .75f;
        state->started = now;
    }
    if (state->pending && now - state->started >= HoldForKeyboardMs) {
        state->pending = false;
        return VR_WAND_KEYBOARD;
    }
    return VR_WAND_NO_SHORTCUT;
}

VrGriplessActions vr_controls_gripless_menu(VrGriplessMenu *state, const VrHand *hand, uint32_t now)
{
    enum { HoldForKeyboardMs = 550 };
    if (!hand || !hand->aim_valid || !vr_hand_button_ready(hand, VR_MENU)) {
        *state = (VrGriplessMenu){0};
        return (VrGriplessActions){0};
    }
    if (!hand->menu) {
        VrWandAction shortcut = VR_WAND_NO_SHORTCUT;
        if (state->held && !state->used)
            shortcut = now - state->started >= HoldForKeyboardMs ? VR_WAND_KEYBOARD : VR_WAND_MENU;
        *state = (VrGriplessMenu){.armed = true};
        return (VrGriplessActions){.shortcut = shortcut};
    }
    if (!state->armed) return (VrGriplessActions){0};
    if (!state->held) {
        state->held = true;
        state->started = now;
    }
    VrGriplessActions actions = {.shifted = true};
    float x = hand->stick.x, y = hand->stick.y;
    bool stick_valid = hand->stick_active && isfinite(x) && isfinite(y);
    bool stick_moved = stick_valid && (fabsf(x) >= .30f || fabsf(y) >= .30f);
    if (!stick_valid || !stick_moved) {
        state->stick = VR_GRIPLESS_STICK_NONE;
        state->stick_centered = stick_valid;
    } else if (state->stick_centered && fabsf(y) > .55f && fabsf(x) > .55f) {
        state->stick = y < 0 ? VR_GRIPLESS_STICK_GRID :
            x < 0 ? VR_GRIPLESS_STICK_VOICE : VR_GRIPLESS_STICK_SCOREBOARD;
        state->stick_centered = false;
    }
    /* Once a diagonal is selected, keep it out of the weapon controls
       until the stick returns to center, even if the hold has ended. */
    actions.stick_consumed = state->stick != VR_GRIPLESS_STICK_NONE ||
        (stick_valid && fabsf(y) > .55f && fabsf(x) > .55f);
    actions.voice = state->stick == VR_GRIPLESS_STICK_VOICE && x < -.30f && y > .30f;
    actions.scoreboard = state->stick == VR_GRIPLESS_STICK_SCOREBOARD && x > .30f && y > .30f;
    actions.grid = state->stick == VR_GRIPLESS_STICK_GRID && y < -.30f && fabsf(x) > .30f;
    if (actions.stick_consumed && !actions.voice && !actions.scoreboard && !actions.grid)
        state->stick = VR_GRIPLESS_STICK_CONSUMED;
    if (stick_moved || hand->stick_click || hand->trigger > .45f) state->used = true;
    if (!state->used && now - state->started >= HoldForKeyboardMs) {
        state->used = true;
        actions.shortcut = VR_WAND_KEYBOARD;
    }
    return actions;
}

VrHand vr_controls_one_hand_light(VrHand hand)
{
    hand.secondary = hand.bumper;
    hand.buttons_ready &= ~(1u << VR_SECONDARY);
    if (vr_hand_button_ready(&hand, VR_BUMPER)) hand.buttons_ready |= 1u << VR_SECONDARY;
    /* A single shared wand pad cannot hold a face button and a stick click. */
    if (hand.pad_left || hand.pad_right) {
        hand.secondary = !hand.pad_gripped;
        hand.squeeze = hand.pad_left ? 1.0f : 0.0f;
    }
    return hand;
}

uint32_t vr_controls_one_hand_offhand(uint32_t *armed, const VrHand *hand)
{
    if (!hand || !(hand->aim_valid || hand->grip_valid)) {
        *armed = 0;
        return 0;
    }
    const uint32_t stick = 1u << VR_STICK_CLICK, secondary = 1u << VR_SECONDARY;
    uint32_t ready = hand->buttons_ready & (stick | secondary);
    uint32_t held = ((hand->stick_click ? stick : 0) | (hand->secondary ? secondary : 0)) & ready;
    uint32_t pressed = held & *armed;
    *armed = ready & ~held;
    return pressed;
}

bool vr_controls_backpack_zone(XrVector3f head, XrVector3f forward, XrVector3f hand, bool wide)
{
    float x = hand.x - head.x, y = hand.y - head.y, z = hand.z - head.z;
    float distance = x*x + y*y + z*z;
    float horizontal = hypotf(x, z), heading = hypotf(forward.x, forward.z);
    return distance <= .40f*.40f && horizontal > .001f && heading > .001f &&
        x*forward.x + z*forward.z < (wide ? -.3f : -.5f) * horizontal * heading;
}

/* Lambda1VR-PC's head-worn goggle gesture in OpenXR's right/up/back axes. */
bool vr_controls_hand_at_head(XrVector3f head, XrQuaternionf orientation, XrVector3f hand)
{
    XrVector3f delta = {hand.x - head.x, hand.y - head.y, hand.z - head.z};
    if (!(delta.x*delta.x + delta.y*delta.y + delta.z*delta.z <= .25f*.25f)) return false;
    XrQuaternionf inverse = {-orientation.x, -orientation.y, -orientation.z, orientation.w};
    XrVector3f local = vr_tracking_rotate(inverse, delta);
    return fabsf(local.x) > fabsf(local.z);
}

VrBackpackAction vr_controls_backpack(VrBackpack *state, const VrHand *hand, bool in_zone,
    const char *owned_weapon, bool selected, bool has_active_weapon, uint32_t now)
{
    VrBackpackAction action = {0};
    bool tracking = hand && hand->grip_valid && isfinite(hand->squeeze);
    bool released = !tracking || hand->squeeze <= .55f;
    if (state->held) {
        action.consume_grip = true;
        state->equipped |= selected;
        if (released) {
            state->held = false;
            state->restore = state->equipped ? selected : owned_weapon != NULL;
        }
    }
    if (!tracking || !has_active_weapon) {
        state->armed = state->hovered = false;
        return action;
    }
    if (state->restore) {
        /* A manual weapon switch during a tracking gap supersedes lastinv. */
        if (!owned_weapon || (state->equipped && !selected) ||
            (!state->equipped && now-state->selected_at >= 750u)) state->restore = false;
        else if (selected) {
            state->restore = false;
            action.command = "lastinv";
        }
        if (action.command) return action;
    }
    bool ready = !state->held && !state->restore && in_zone && owned_weapon && !selected;
    action.pulse = ready && !state->hovered;
    state->hovered = ready;
    if (released) state->armed = true;
    if (hand->squeeze > .75f && state->armed) {
        state->armed = false;
        if (ready) {
            state->selected_at = now;
            state->held = action.consume_grip = true;
            state->equipped = false;
            action.command = owned_weapon;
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

bool vr_controls_melee(VrMeleeSwing *state, int weapon, XrVector3f head, XrVector3f grip, XrTime time)
{
    /* Lambda1VR's Sven weapon thresholds converted from 40 game units per metre. */
    float threshold;
    switch (weapon) {
    case SVENVR_WEAPON_CROWBAR: threshold = 1.f; break;
    case SVENVR_WEAPON_PIPEWRENCH: threshold = 1.75f; break;
    default:
        *state = (VrMeleeSwing){0};
        return false;
    }
    /* Remove room-scale walking from the hand motion. */
    XrVector3f position = {grip.x - head.x, grip.y - head.y, grip.z - head.z};
    if (time <= 0 || !isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z)) {
        *state = (VrMeleeSwing){0};
        return false;
    }
    if (state->weapon == weapon && time == state->time) return false;
    const VrMeleeSwing previous = *state;
    *state = (VrMeleeSwing){.position = position, .time = time, .weapon = weapon};
    XrDuration elapsed = time - previous.time;
    if (previous.weapon != weapon || elapsed < 2000000 || elapsed > 100000000) return false;

    float distance = hypotf(hypotf(position.x - previous.position.x, position.y - previous.position.y),
        position.z - previous.position.z);
    float speed = distance / (elapsed * 1e-9f);
    if (distance > .35f || speed > 12.f) return false;

    state->ready = speed < threshold * .55f || (previous.ready && speed < threshold);
    return previous.ready && speed >= threshold;
}

bool vr_controls_grenade_throw(VrGrenadeThrow *state, bool available, bool held,
    XrVector3f head, XrVector3f grip, const XrVector3f *tracked_velocity, XrTime time, XrVector3f *velocity)
{
    const XrDuration sample_gap = 100000000, pin_delay = 500000000;
    XrVector3f position = {grip.x - head.x, grip.y - head.y, grip.z - head.z};
    if (!available || time <= 0 || time < state->sampled ||
        !isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z)) {
        *state = (VrGrenadeThrow){0};
        return false;
    }
    if (!state->pressed) {
        if (held) *state = (VrGrenadeThrow){.position = position, .pressed = time, .sampled = time};
        return false;
    }

    XrDuration elapsed = time - state->sampled;
    if (elapsed >= 2000000) {
        XrVector3f delta = {position.x - state->position.x, position.y - state->position.y,
                            position.z - state->position.z};
        float distance = hypotf(hypotf(delta.x, delta.y), delta.z);
        float seconds = elapsed * 1e-9f;
        float speed = distance / seconds;
        if (elapsed > sample_gap || distance > .35f || speed > 12.f)
            state->swung = 0;
        else if (speed >= .75f) {
            state->velocity = (XrVector3f){delta.x / seconds, delta.y / seconds, delta.z / seconds};
            if (tracked_velocity) {
                XrVector3f v = *tracked_velocity;
                float tracked_speed = hypotf(hypotf(v.x, v.y), v.z);
                float dot = v.x * delta.x + v.y * delta.y + v.z * delta.z;
                /* Require agreement with head-relative motion to reject walking and tracking jumps. */
                if (tracked_speed >= .75f && tracked_speed <= 12.f && dot >= .5f * tracked_speed * distance)
                    state->velocity = v;
            }
            state->swung = time;
        }
        state->position = position;
        state->sampled = time;
    }
    if (held) return false;
    bool released = time - state->pressed >= pin_delay && state->swung &&
        time - state->swung <= sample_gap;
    if (released) *velocity = state->velocity;
    *state = (VrGrenadeThrow){0};
    return released;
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
