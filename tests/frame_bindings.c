#include "controls.h"
#include "../tools/xr_probe_bindings.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static char paths[512][XR_MAX_PATH_LENGTH];
static unsigned path_count;
static char action_names[VR_ACTION_COUNT][XR_MAX_ACTION_NAME_SIZE];
static unsigned action_count;
static unsigned frame_bindings;
static unsigned frame_profiles;
static unsigned fallback_bindings;
static bool touch_active, touched, selected, pad_active, pad_pressed, sample_pose, tracked_position, invalid_pose;
static bool squeeze_pressed, keyboard_pressed, scoreboard_pressed;
static bool keyboard_active = true;
static bool strict_probe, probe_session_loss;
static unsigned probe_action_queries;
static XrPath runtime_profiles[2];
static XrResult sync_result = XR_SUCCESS, profile_result = XR_SUCCESS;
static XrPath profile_failed_hand;
static bool click_active = true, pad_click_active = true, analog_active;
static unsigned inactive_click_hand, inactive_secondary_hand, inactive_touch_hand, pending_pose_source;
static unsigned inactive_pose_source, located_poses;
static unsigned untracked_orientation_source;
static unsigned untracked_hand;
static float aim_orientation_w = 1.0f;
static bool sample_grip_velocity, invalid_grip_velocity;
static bool secondary_pressed;
static unsigned inactive_stick_hand, inactive_analog_hand;
static float analog_value;
static XrVector2f stick_position = {.5f, -.5f}, pad_position;
static unsigned profiles_seen;
static bool profile_valid = true;
enum { PicoSdkUltraProfile = 19, PicoG3Profile, ProfileCount };
static bool partial_profile_fixture;
static unsigned reverb_attempts, unavailable_profile_attempts;
static uint32_t reverb_defaults, reverb_retained;
static XrPath reverb_expected[2 * VR_ACTION_COUNT], reverb_accepted[2 * VR_ACTION_COUNT];
static const char *const expected_profiles[ProfileCount] = {
    "/interaction_profiles/oculus/touch_controller",
    "/interaction_profiles/valve/index_controller",
    "/interaction_profiles/microsoft/motion_controller",
    "/interaction_profiles/htc/vive_controller",
    "/interaction_profiles/khr/simple_controller",
    SVENVR_FRAME_PROFILE,
    "/interaction_profiles/hp/mixed_reality_controller",
    "/interaction_profiles/htc/vive_cosmos_controller",
    "/interaction_profiles/facebook/touch_controller_pro",
    "/interaction_profiles/meta/touch_controller_plus",
    "/interaction_profiles/meta/touch_pro_controller",
    "/interaction_profiles/meta/touch_plus_controller",
    "/interaction_profiles/meta/touch_controller_rift_cv1",
    "/interaction_profiles/meta/touch_controller_quest_1_rift_s",
    "/interaction_profiles/meta/touch_controller_quest_2",
    "/interaction_profiles/bytedance/pico_neo3_controller",
    "/interaction_profiles/bytedance/pico4_controller",
    "/interaction_profiles/bytedance/pico_ultra_controller_bd",
    "/interaction_profiles/khr/generic_controller",
    "/interaction_profiles/bytedance/pico4s_controller",
    "/interaction_profiles/bytedance/pico_g3_controller",
};

XRAPI_ATTR XrResult XRAPI_CALL xrStringToPath(XrInstance instance, const char *name, XrPath *path)
{
    (void)instance;
    if (path_count == sizeof(paths) / sizeof(paths[0])) return XR_ERROR_LIMIT_REACHED;
    strcpy(paths[path_count], name);
    *path = ++path_count;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSet(XrInstance instance,
    const XrActionSetCreateInfo *info, XrActionSet *set)
{
    (void)instance;
    (void)info;
    *set = (XrActionSet)(uintptr_t)1;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrCreateAction(XrActionSet set, const XrActionCreateInfo *info,
    XrAction *action)
{
    (void)set;
    if (action_count == VR_ACTION_COUNT || info->countSubactionPaths != 2)
        return XR_ERROR_VALIDATION_FAILURE;
    strcpy(action_names[action_count], info->actionName);
    *action = (XrAction)(uintptr_t)++action_count;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrSuggestInteractionProfileBindings(XrInstance instance,
    const XrInteractionProfileSuggestedBinding *info)
{
    (void)instance;
    const char *profile = paths[info->interactionProfile - 1];
    unsigned index = 0;
    while (index < ProfileCount && strcmp(profile, expected_profiles[index])) ++index;
    if (partial_profile_fixture &&
        !strcmp(profile, "/interaction_profiles/bytedance/pico4s_controller")) {
        ++unavailable_profile_attempts;
        return XR_ERROR_PATH_UNSUPPORTED;
    }
    if (partial_profile_fixture &&
        !strcmp(profile, "/interaction_profiles/hp/mixed_reality_controller")) {
        bool unsupported = false;
        for (uint32_t i = 0; i < info->countSuggestedBindings; ++i) {
            XrPath binding = info->suggestedBindings[i].binding;
            const char *path = paths[binding - 1];
            if (!strcmp(path, "/user/hand/right/input/menu/click") ||
                !strcmp(path, "/user/hand/right/output/haptic")) unsupported = true;
            else if (!reverb_attempts) reverb_expected[reverb_defaults++] = binding;
        }
        ++reverb_attempts;
        if (unsupported) return XR_ERROR_PATH_UNSUPPORTED;
        reverb_retained = info->countSuggestedBindings;
        for (uint32_t i = 0; i < reverb_retained; ++i)
            reverb_accepted[i] = info->suggestedBindings[i].binding;
        return XR_SUCCESS;
    }
    if (index == ProfileCount || (profiles_seen & (1u << index))) {
        profile_valid = false;
        return XR_ERROR_VALIDATION_FAILURE;
    }
    profiles_seen |= 1u << index;
    enum { Grip = 1, Aim = 2, Trigger = 4, Squeeze = 8, Stick = 16, Click = 32,
        Primary = 64, Secondary = 128, Menu = 256, Haptic = 512, Pad = 1024, Bumper = 2048,
        Keyboard = 4096, Scoreboard = 8192, TriggerClick = 16384, SqueezeClick = 32768 };
    unsigned bound[2] = {0};
    for (uint32_t i = 0; i < info->countSuggestedBindings; ++i) {
        const XrActionSuggestedBinding *binding = &info->suggestedBindings[i];
        const char *path = paths[binding->binding - 1];
        const char *action = action_names[(uintptr_t)binding->action - 1];
        bool right = !strncmp(path, "/user/hand/right/", 17);
        const char *component = path + (right ? 16 : 15);
        unsigned mask = 0;
        if (!strcmp(action, "grip_pose") && !strcmp(component, "/input/grip/pose")) mask = Grip;
        if (!strcmp(action, "aim_pose") && !strcmp(component, "/input/aim/pose")) mask = Aim;
        if ((!strcmp(action, "trigger") && !strcmp(component, "/input/trigger/value")) ||
            (!strcmp(action, "trigger_click") && !strcmp(component, "/input/select/click"))) mask = Trigger;
        if (!strcmp(action, "trigger_click") && !strcmp(component, "/input/trigger/click")) mask = TriggerClick;
        if (!strcmp(action, "squeeze") && !strcmp(component, "/input/squeeze/value")) mask = Squeeze;
        if (!strcmp(action, "squeeze_click") && !strcmp(component, "/input/squeeze/click")) mask = SqueezeClick;
        if (!strcmp(action, "stick") && (!strcmp(component, "/input/thumbstick") ||
            !strcmp(component, "/input/trackpad"))) mask = Stick;
        if (!strcmp(action, "stick_click") && !strcmp(component, "/input/thumbstick/click")) mask = Click;
        if (!strcmp(action, "primary") && (!strcmp(component, "/input/a/click") ||
            !strcmp(component, "/input/x/click") || !strcmp(component, "/input/dpad_down/click") ||
            !strcmp(component, "/input/primary/click"))) mask = Primary;
        if (!strcmp(action, "secondary") && (!strcmp(component, "/input/b/click") ||
            !strcmp(component, "/input/y/click") || !strcmp(component, "/input/dpad_right/click") ||
            !strcmp(component, "/input/secondary/click"))) mask = Secondary;
        if (!strcmp(action, "menu") && (!strcmp(component, "/input/menu/click") ||
            !strcmp(component, "/input/view/click"))) mask = Menu;
        if (!strcmp(action, "haptic") && !strcmp(component, "/output/haptic")) mask = Haptic;
        if (!strcmp(action, "pad_click") && !strcmp(component, "/input/trackpad/click")) mask = Pad;
        if (!strcmp(action, "bumper") && (!strcmp(component, "/input/bumper/click") ||
            !strcmp(component, "/input/shoulder/click"))) mask = Bumper;
        if (!strcmp(action, "keyboard") &&
            !strcmp(component, right ? "/input/y/click" : "/input/dpad_up/click")) mask = Keyboard;
        if (!strcmp(action, "scoreboard") &&
            !strcmp(component, right ? "/input/x/click" : "/input/dpad_left/click")) mask = Scoreboard;
        if (bound[right] & mask) profile_valid = false;
        bound[right] |= mask;
    }
    unsigned both = Grip | Aim | Trigger | Haptic;
    if (index != 4) both |= Stick | (index == 2 || index == 3 || index == 7 ? SqueezeClick : Squeeze);
    if (index == 2 || index == 3) both |= Pad;
    if (index != 3 && index != 4) both |= Click;
    if (index != 2 && index != 3 && index != 4) both |= Primary | Secondary;
    if (index == 5 || index == 7) both |= Bumper;
    if (index == 5) both |= Keyboard | Scoreboard;
    bool pico = (index >= 15 && index <= 17) || index == PicoSdkUltraProfile;
    if (index == 1 || index == 3 || index == 5 || index == 7 || pico)
        both |= TriggerClick;
    if (index == 5 || pico) both |= SqueezeClick;
    if (index == PicoG3Profile) {
        both = Grip | Aim | Trigger | TriggerClick | Stick | Click | Menu;
        if (bound[0] != both || bound[1] != both || info->countSuggestedBindings != 14)
            profile_valid = false;
        return XR_SUCCESS;
    }
    if ((bound[0] & both) != both || (bound[1] & both) != both ||
        (index != 1 && index != 18 && !(bound[0] & Menu)) ||
        ((index == 2 || index == 3 || index == 4 || index == 5 || index == 6 || index == 15) &&
            !(bound[1] & Menu)) ||
        (pico && index != 15 && (bound[1] & Menu)))
        profile_valid = false;
    if (strcmp(profile, SVENVR_FRAME_PROFILE)) {
        bool vive = !strcmp(profile, "/interaction_profiles/htc/vive_controller");
        bool simple = !strcmp(profile, "/interaction_profiles/khr/simple_controller");
        if (!vive && !simple) return XR_SUCCESS;
        for (uint32_t i = 0; i < info->countSuggestedBindings; ++i) {
            const XrActionSuggestedBinding *binding = &info->suggestedBindings[i];
            const char *path = paths[binding->binding - 1];
            const char *action = action_names[(uintptr_t)binding->action - 1];
            unsigned hand = !strncmp(path, "/user/hand/right/", 17);
            const char *component = path + (hand ? 16 : 15);
            if (vive && !strcmp(component, "/input/trackpad") && !strcmp(action, "stick"))
                fallback_bindings |= 1u << hand;
            if (vive && !strcmp(component, "/input/trackpad/touch") && !strcmp(action, "trackpad_touch"))
                fallback_bindings |= 1u << (2 + hand);
            if (simple && !strcmp(component, "/input/select/click") && !strcmp(action, "trigger_click"))
                fallback_bindings |= 1u << (4 + hand);
        }
        return XR_SUCCESS;
    }
    ++frame_profiles;
    static const struct { const char *path, *action; } expected[] = {
        {"/user/hand/left/input/grip/pose", "grip_pose"},
        {"/user/hand/left/input/aim/pose", "aim_pose"},
        {"/user/hand/left/input/view/click", "menu"},
        {"/user/hand/left/input/dpad_down/click", "primary"},
        {"/user/hand/left/output/haptic", "haptic"},
        {"/user/hand/left/input/dpad_up/click", "keyboard"},
        {"/user/hand/left/input/dpad_left/click", "scoreboard"},
        {"/user/hand/right/input/grip/pose", "grip_pose"},
        {"/user/hand/right/input/aim/pose", "aim_pose"},
        {"/user/hand/right/input/menu/click", "menu"},
        {"/user/hand/right/input/a/click", "primary"},
        {"/user/hand/right/output/haptic", "haptic"},
        {"/user/hand/right/input/y/click", "keyboard"},
        {"/user/hand/right/input/x/click", "scoreboard"},
    };
    for (uint32_t i = 0; i < info->countSuggestedBindings; ++i) {
        const XrActionSuggestedBinding *binding = &info->suggestedBindings[i];
        const char *path = paths[binding->binding - 1];
        const char *action = action_names[(uintptr_t)binding->action - 1];
        for (unsigned j = 0; j < sizeof(expected) / sizeof(expected[0]); ++j) {
            if (!strcmp(path, expected[j].path) && !strcmp(action, expected[j].action))
                frame_bindings |= 1u << j;
        }
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrSyncActions(XrSession session, const XrActionsSyncInfo *info)
{
    (void)session;
    (void)info;
    return sync_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetCurrentInteractionProfile(XrSession session, XrPath hand,
    XrInteractionProfileState *state)
{
    (void)session;
    if (hand < 1 || hand > 2) return XR_ERROR_PATH_UNSUPPORTED;
    if (profile_result != XR_SUCCESS) return profile_result;
    if (hand == profile_failed_hand) return XR_ERROR_RUNTIME_FAILURE;
    state->interactionProfile = runtime_profiles[hand-1];
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrCreateActionSpace(XrSession session,
    const XrActionSpaceCreateInfo *info, XrSpace *space)
{
    (void)session;
    unsigned action = (unsigned)(uintptr_t)info->action - 1;
    if (action > VR_AIM || info->subactionPath < 1 || info->subactionPath > 2 ||
        info->poseInActionSpace.orientation.w != 1)
        return XR_ERROR_VALIDATION_FAILURE;
    *space = (XrSpace)(uintptr_t)(2 * action + info->subactionPath);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrAttachSessionActionSets(XrSession session,
    const XrSessionActionSetsAttachInfo *info)
{
    (void)session;
    return info->countActionSets == 1 ? XR_SUCCESS : XR_ERROR_VALIDATION_FAILURE;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStatePose(XrSession session,
    const XrActionStateGetInfo *info, XrActionStatePose *state)
{
    (void)session;
    unsigned action = (unsigned)(uintptr_t)info->action - 1;
    if (action > VR_AIM || info->subactionPath < 1 || info->subactionPath > 2)
        return XR_ERROR_VALIDATION_FAILURE;
    unsigned source = 2*action + (unsigned)info->subactionPath;
    state->isActive = sample_pose && source != inactive_pose_source;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrLocateSpace(XrSpace source, XrSpace base, XrTime time,
    XrSpaceLocation *location)
{
    (void)source;
    (void)base;
    (void)time;
    location->locationFlags = 0;
    if (sample_pose && source) {
        ++located_poses;
        location->locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT |
            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
        if ((uintptr_t)source == untracked_orientation_source)
            location->locationFlags &= ~XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
        if (untracked_hand && ((uintptr_t)source == untracked_hand || (uintptr_t)source == untracked_hand + 2))
            location->locationFlags = 0;
        if (tracked_position) location->locationFlags |= XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
        float w = (uintptr_t)source > 2 ? aim_orientation_w : 1.0f;
        location->pose = (XrPosef){.orientation = {.w = invalid_pose ? NAN : w},
            .position = {.x = (float)(uintptr_t)source}};
        if (sample_grip_velocity && location->next) {
            XrSpaceVelocity *velocity = location->next;
            if (velocity->type != XR_TYPE_SPACE_VELOCITY || (uintptr_t)source > 2)
                return XR_ERROR_VALIDATION_FAILURE;
            velocity->velocityFlags = XR_SPACE_VELOCITY_LINEAR_VALID_BIT;
            velocity->linearVelocity = (XrVector3f){.x = (float)(uintptr_t)source, .z = -2.f};
            if (invalid_grip_velocity && (uintptr_t)source == 1) velocity->linearVelocity.y = NAN;
        }
    }
    return (uintptr_t)source == pending_pose_source ? XR_SESSION_LOSS_PENDING : XR_SUCCESS;
}

static bool head_relative_pointer(const VrControls *controls)
{
    const XrSpace view = (XrSpace)(uintptr_t)5;
    XrPosef aim;
    aim_orientation_w = .997f;
    /* Keep orientation-only aim useful with a valid inferred position. */
    tracked_position = false;
    if (!vr_controls_locate_aim(controls->aim[0], view, 42, &aim) ||
        aim.position.x != 3.0f || aim.orientation.w != 1.0f) return false;
    untracked_orientation_source = 3;
    if (vr_controls_locate_aim(controls->aim[0], view, 42, &aim) ||
        !vr_controls_locate_aim(controls->aim[1], view, 42, &aim) || aim.position.x != 4.0f)
        return false;
    untracked_orientation_source = 0;
    pending_pose_source = 3;
    if (vr_controls_locate_aim(controls->aim[0], view, 42, &aim) || aim.position.x != 4.0f)
        return false;
    pending_pose_source = 0;
    aim_orientation_w = .5f;
    if (vr_controls_locate_aim(controls->aim[0], view, 42, &aim) || aim.position.x != 4.0f)
        return false;
    aim_orientation_w = 1.0f;
    tracked_position = true;
    return vr_controls_locate_aim(controls->aim[0], view, 42, &aim) && aim.position.x == 3.0f;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateBoolean(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateBoolean *state)
{
    (void)session;
    const char *name = action_names[(uintptr_t)info->action - 1];
    if (strict_probe) {
        ++probe_action_queries;
        state->isActive = strcmp(name, "secondary") || info->subactionPath != inactive_secondary_hand;
        return XR_SUCCESS;
    }
    if (!strcmp(name, "trackpad_touch")) {
        state->isActive = touch_active && info->subactionPath != inactive_touch_hand;
        state->currentState = touched;
    }
    if (!strcmp(name, "pad_click")) {
        state->isActive = pad_click_active;
        state->currentState = pad_pressed;
    }
    if (!strcmp(name, "trigger_click")) {
        state->isActive = click_active && info->subactionPath != inactive_click_hand;
        state->currentState = selected;
    }
    if (!strcmp(name, "squeeze_click")) {
        state->isActive = click_active && info->subactionPath != inactive_click_hand;
        state->currentState = squeeze_pressed;
    }
    if (keyboard_active && !strcmp(name, "keyboard") && info->subactionPath == 1) {
        state->isActive = XR_TRUE;
        state->currentState = keyboard_pressed;
    }
    if (!strcmp(name, "scoreboard") && info->subactionPath == 2) {
        state->isActive = XR_TRUE;
        state->currentState = scoreboard_pressed;
    }
    if (!strcmp(name, "secondary")) {
        state->isActive = info->subactionPath != inactive_secondary_hand;
        state->currentState = secondary_pressed;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateVector2f(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateVector2f *state)
{
    (void)session;
    if (strict_probe) ++probe_action_queries;
    bool pad = !strcmp(action_names[(uintptr_t)info->action - 1], "pad_position");
    state->isActive = pad ? pad_active : info->subactionPath != inactive_stick_hand;
    state->currentState = pad ? pad_position : stick_position;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateFloat(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateFloat *state)
{
    (void)session;
    if (strict_probe) {
        ++probe_action_queries;
        if (probe_session_loss) return XR_SESSION_LOSS_PENDING;
    }
    state->isActive = analog_active && info->subactionPath != inactive_analog_hand;
    state->currentState = analog_value;
    return XR_SUCCESS;
}

static bool preflight_binding_recovery(const VrControls *controls)
{
    strict_probe = analog_active = true;
    uint32_t missing[2] = {0};
    inactive_secondary_hand = controls->hands[1];
    if (probe_frame_bindings(XR_NULL_HANDLE, controls, missing) != XR_SUCCESS ||
        missing[0] || missing[1] != (1u << VR_SECONDARY)) return false;
    inactive_secondary_hand = 0;
    inactive_stick_hand = controls->hands[0];
    if (probe_frame_bindings(XR_NULL_HANDLE, controls, missing) != XR_SUCCESS ||
        missing[0] != (1u << VR_STICK) || missing[1]) return false;
    inactive_stick_hand = 0;
    if (probe_frame_bindings(XR_NULL_HANDLE, controls, missing) != XR_SUCCESS ||
        missing[0] || missing[1]) return false;
    probe_action_queries = 0;
    probe_session_loss = true;
    bool stopped = probe_frame_bindings(XR_NULL_HANDLE, controls, missing) == XR_SESSION_LOSS_PENDING &&
        probe_action_queries == 1;
    strict_probe = probe_session_loss = analog_active = false;
    return stopped;
}

static bool weapon_gestures(void)
{
    VrWeaponInput input = {0};
    VrHand hand = {.grip_valid = true, .aim_valid = true, .squeeze = 1};
    const uint32_t longer_window = 350;
    vr_controls_weapon(&input, &hand, false, 10, longer_window);
    hand.squeeze = 0;
    if (!vr_controls_weapon(&input, &hand, false, 309, longer_window).reload) return false;
    hand.squeeze = 1;
    vr_controls_weapon(&input, &hand, false, UINT32_MAX - 49, longer_window);
    if (vr_controls_weapon(&input, &hand, false, 299, longer_window).shifted ||
        !vr_controls_weapon(&input, &hand, false, 300, longer_window).shifted) return false;
    hand.squeeze = 0;
    if (vr_controls_weapon(&input, &hand, false, 301, longer_window).reload) return false;
    input = (VrWeaponInput){0};
    hand.squeeze = 1;
    if (vr_controls_weapon(&input, &hand, false, 0, VR_RELOAD_WINDOW_MS).reload) return false;
    hand.squeeze = .6f;
    if (vr_controls_weapon(&input, &hand, false, 100, VR_RELOAD_WINDOW_MS).reload) return false;
    hand.squeeze = 0;
    if (!vr_controls_weapon(&input, &hand, false, 199, VR_RELOAD_WINDOW_MS).reload ||
        vr_controls_weapon(&input, &hand, false, 200, VR_RELOAD_WINDOW_MS).reload) return false;

    hand.squeeze = 1;
    vr_controls_weapon(&input, &hand, false, 300, VR_RELOAD_WINDOW_MS);
    hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, false, 499, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY ||
        vr_controls_weapon(&input, &hand, false, 500, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY) return false;
    hand.trigger = 0;
    if (vr_controls_weapon(&input, &hand, false, 510, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_NONE) return false;
    hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, false, 520, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_SECONDARY) return false;
    hand.squeeze = 0;
    VrWeaponActions action = vr_controls_weapon(&input, &hand, false, 525, VR_RELOAD_WINDOW_MS);
    if (action.reload || action.fire != VR_FIRE_SECONDARY) return false;
    hand.trigger = .50f;
    if (vr_controls_weapon(&input, &hand, false, 530, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_SECONDARY) return false;
    hand.trigger = .44f;
    if (vr_controls_weapon(&input, &hand, false, 540, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_NONE) return false;

    hand.squeeze = hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, true, 550, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_NONE ||
        vr_controls_weapon(&input, &hand, false, 560, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_NONE) return false;
    hand.aim_valid = false;
    vr_controls_weapon(&input, &hand, false, 565, VR_RELOAD_WINDOW_MS);
    hand.aim_valid = true;
    action = vr_controls_weapon(&input, &hand, false, 570, VR_RELOAD_WINDOW_MS);
    if (action.reload || action.fire != VR_FIRE_NONE) return false;
    hand.squeeze = hand.trigger = 0;
    action = vr_controls_weapon(&input, &hand, false, 580, VR_RELOAD_WINDOW_MS);
    if (action.reload || action.fire != VR_FIRE_NONE) return false;
    hand.trigger = 1;
    return vr_controls_weapon(&input, &hand, false, 590, VR_RELOAD_WINDOW_MS).fire == VR_FIRE_PRIMARY;
}

static bool inventory_gestures(void)
{
    VrInventoryStick input = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true, .stick = {0, .8f}};
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false)) return false;
    hand.stick.y = 0;
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false) || !input.ready) return false;
    hand.stick = (XrVector2f){.72f, .72f};
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false)) return false;
    hand.stick.x = .1f;
    const char *command = vr_controls_inventory_step(&input, &hand, 0, 0, false);
    if (!command || strcmp(command, "invprev") || vr_controls_inventory_step(&input, &hand, 0, 0, false)) return false;
    hand.stick.y = .42f;
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false) || input.ready) return false;
    hand.stick.y = -.82f;
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false)) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&input, &hand, 0, 0, false);
    hand.stick.y = -.82f;
    command = vr_controls_inventory_step(&input, &hand, 0, 0, false);
    if (!command || strcmp(command, "invnext")) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&input, &hand, 0, 0, false);
    hand.stick_active = false;
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false) || input.ready) return false;
    hand.stick_active = true;
    hand.stick.y = -.82f;
    if (vr_controls_inventory_step(&input, &hand, 0, 0, false)) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&input, &hand, 0, 0, false);
    return !vr_controls_inventory_step(&input, NULL, 0, 0, false) && !input.ready;
}

static bool inventory_hold(bool up_next)
{
    VrInventoryStick input = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true};
    if (vr_controls_inventory_step(&input, &hand, 0, 150, up_next)) return false;
    hand.stick.y = .95f;
    if (vr_controls_inventory_step(&input, &hand, 10, 150, up_next)) return false;
    hand.stick = (XrVector2f){.55f, .95f};
    if (vr_controls_inventory_step(&input, &hand, 100, 150, up_next)) return false;
    hand.stick.x = 0;
    if (vr_controls_inventory_step(&input, &hand, 101, 150, up_next) ||
        vr_controls_inventory_step(&input, &hand, 250, 150, up_next)) return false;
    const char *step = vr_controls_inventory_step(&input, &hand, 251, 150, up_next);
    if (!step || strcmp(step, up_next ? "invnext" : "invprev") ||
        vr_controls_inventory_step(&input, &hand, 252, 150, up_next)) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&input, &hand, 260, 150, up_next);
    hand.stick.y = -.95f;
    step = vr_controls_inventory_step(&input, &hand, 270, 150, up_next);
    if (!step || strcmp(step, up_next ? "invprev" : "invnext")) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&input, &hand, 4300, 150, up_next);
    hand.stick.y = -.95f;
    if (vr_controls_inventory_step(&input, &hand, 4310, 150, up_next)) return false;
    hand.stick_active = false;
    vr_controls_inventory_step(&input, &hand, 4400, 150, up_next);
    hand.stick_active = true;
    return !vr_controls_inventory_step(&input, &hand, 4460, 150, up_next) && !input.ready;
}

static bool inventory_confirmation(void)
{
    VrInventorySelection selection = {.last_step = 100, .pending = true};
    if (vr_controls_inventory_confirm(&selection, .95f, 110) || !selection.pending ||
        vr_controls_inventory_confirm(&selection, .45f, 120) || !selection.trigger_ready ||
        vr_controls_inventory_confirm(&selection, .52f, 130) ||
        !vr_controls_inventory_confirm(&selection, .56f, 140) || selection.pending ||
        vr_controls_inventory_confirm(&selection, .90f, 150)) return false;
    selection = (VrInventorySelection){.last_step = 200, .pending = true, .trigger_ready = true};
    if (vr_controls_inventory_confirm(&selection, NAN, 201) || selection.pending) return false;
    selection = (VrInventorySelection){.last_step = UINT32_MAX - 100, .pending = true, .trigger_ready = true};
    if (vr_controls_inventory_confirm(&selection, 0, 3898) || !selection.pending ||
        vr_controls_inventory_confirm(&selection, .9f, 3899) || selection.pending) return false;
    return true;
}

static bool backpack_gestures(void)
{
    const XrVector3f head = {0, 1.7f, 0}, forward = {0, 0, -1};
    if (!vr_controls_backpack_zone(head, forward, (XrVector3f){.12f, 1.6f, .24f}, false) ||
        vr_controls_backpack_zone(head, forward, (XrVector3f){0, 1.6f, -.24f}, false) ||
        vr_controls_backpack_zone(head, forward, (XrVector3f){0, 1.7f, .41f}, false) ||
        vr_controls_backpack_zone(head, (XrVector3f){0, 1, 0}, (XrVector3f){0, 1.7f, .2f}, false))
        return false;
    const char *crowbar = "weapon_crowbar", *wrench = "weapon_pipewrench";
    VrBackpack state = {0};
    VrHand hand = {.grip_valid = true, .squeeze = 0};
    VrBackpackAction action = vr_controls_backpack(&state, &hand, true, crowbar, false, true, 0);
    if (!action.pulse || action.command || action.consume_grip) return false;
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, crowbar, false, true, 50);
    if (!action.command || strcmp(action.command, "weapon_crowbar") || !action.consume_grip) return false;
    action = vr_controls_backpack(&state, &hand, false, crowbar, true, true, 100);
    if (action.command || !action.consume_grip) return false;
    hand.squeeze = 0;
    action = vr_controls_backpack(&state, &hand, false, crowbar, true, true, 115);
    if (!action.command || strcmp(action.command, "lastinv") || !action.consume_grip) return false;
    if (vr_controls_backpack(&state, &hand, false, crowbar, true, true, 125).command) return false;

    vr_controls_backpack(&state, &hand, true, crowbar, false, true, 200);
    hand.squeeze = 1;
    if (!vr_controls_backpack(&state, &hand, true, crowbar, false, true, 210).command) return false;
    hand.squeeze = 0;
    if (vr_controls_backpack(&state, &hand, false, crowbar, false, true, 225).command) return false;
    action = vr_controls_backpack(&state, &hand, false, crowbar, true, true, 300);
    if (!action.command || strcmp(action.command, "lastinv")) return false;

    vr_controls_backpack(&state, &hand, true, NULL, false, true, 400);
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, NULL, false, true, 410);
    if (action.command || action.pulse || action.consume_grip) return false;
    hand.squeeze = 0;
    vr_controls_backpack(&state, &hand, true, crowbar, false, true, 500);
    hand.squeeze = 1;
    if (!vr_controls_backpack(&state, &hand, true, crowbar, false, true, 510).command) return false;
    vr_controls_backpack(&state, &hand, true, crowbar, true, true, 520);
    vr_controls_backpack(&state, NULL, false, crowbar, true, true, 530);
    VrBackpack switched = state;
    action = vr_controls_backpack(&switched, &hand, true, crowbar, false, true, 1450);
    if (action.command || switched.restore || !action.pulse) return false;
    if (vr_controls_backpack(&switched, &hand, false, crowbar, true, true, 1500).command) return false;
    action = vr_controls_backpack(&state, &hand, true, crowbar, true, true, 1450);
    if (!action.command || strcmp(action.command, "lastinv")) return false;

    XrVector3f beside_shoulder = {.30f, 1.7f, .12f};
    if (!vr_controls_backpack_zone(head, forward, beside_shoulder, true) ||
        vr_controls_backpack_zone(head, forward, beside_shoulder, false)) return false;

    state = (VrBackpack){0};
    hand.squeeze = 0;
    action = vr_controls_backpack(&state, &hand, true, NULL, false, true, 1500);
    if (action.command || action.pulse) return false;
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, NULL, false, true, 1510);
    if (action.command || action.pulse || action.consume_grip) return false;
    hand.squeeze = 0;
    vr_controls_backpack(&state, &hand, true, wrench, false, true, 1515);
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, wrench, false, true, 1520);
    if (!action.command || strcmp(action.command, "weapon_pipewrench") || !action.consume_grip) return false;
    hand.squeeze = 0;
    action = vr_controls_backpack(&state, &hand, false, wrench, true, true, 1530);
    return action.command && !strcmp(action.command, "lastinv") && action.consume_grip;
}

static bool reach_use_gestures(void)
{
    VrUseReach reach = {0};
    const XrVector3f head = {0, 1.7f, 0};
    const XrVector3f near = {0, 1.0f, -.24f}, far = {.24f, 1.4f, -.30f};
    const XrVector3f edge = {0, 1.4f, -.33f};
    if (vr_controls_reach_use(&reach, true, head, far, .35f) ||
        vr_controls_reach_use(&reach, true, head, near, .35f) ||
        !vr_controls_reach_use(&reach, true, head, far, .35f) ||
        !vr_controls_reach_use(&reach, true, head, edge, .35f) ||
        vr_controls_reach_use(&reach, true, head, near, .35f) ||
        !vr_controls_reach_use(&reach, true, head, far, .35f)) return false;
    /* Brace, menu or tracking loss all make the gesture unavailable. */
    if (vr_controls_reach_use(&reach, false, head, far, .35f) ||
        vr_controls_reach_use(&reach, true, head, far, .35f)) return false;
    vr_controls_reach_use(&reach, true, head, near, .35f);
    return vr_controls_reach_use(&reach, true, head, far, .35f) &&
        !vr_controls_reach_use(&reach, true, head, (XrVector3f){NAN, 0, 0}, .35f);
}

static bool heading_at_vertical(void)
{
    const float half_radians = .00872664626f;
    const float yaw = 60;
    const float sin_yaw = sinf(yaw * half_radians), cos_yaw = cosf(yaw * half_radians);
    const float pitches[] = {0, 89, 90, 91, -89, -90, -91};
    for (unsigned i = 0; i < sizeof(pitches) / sizeof(pitches[0]); ++i) {
        float sin_pitch = sinf(pitches[i] * half_radians);
        float cos_pitch = cosf(pitches[i] * half_radians);
        XrQuaternionf head = {sin_pitch*cos_yaw, cos_pitch*sin_yaw, -sin_pitch*sin_yaw, cos_pitch*cos_yaw};
        float angles[3];
        float pitch = pitches[i];
        if (fabsf(pitch) > 90) pitch = copysignf(180 - fabsf(pitch), pitch);
        if (!vr_controls_heading_angles(head, angles) || fabsf(angles[1] - yaw) > .01f ||
            fabsf(angles[0] + pitch) > .01f || fabsf(angles[2]) > .01f) return false;
        if (fabsf(pitches[i]) > 90 && (!vr_controls_aim_angles(head, NULL, 0, angles) ||
            fabsf(remainderf(angles[1] - yaw - 180, 360)) > .01f)) return false;
    }
    return true;
}

static bool support_face_button(void)
{
    const XrVector3f head = {0, 1.5f, 0};
    const XrQuaternionf straight = {.w = 1}, turned = {.y = .70710678f, .w = .70710678f};
    if (!vr_controls_hand_at_head(head, straight, (XrVector3f){.25f, 1.5f, 0}) ||
        !vr_controls_hand_at_head(head, straight, (XrVector3f){-.20f, 1.5f, 0}) ||
        vr_controls_hand_at_head(head, straight, (XrVector3f){.26f, 1.5f, 0}) ||
        vr_controls_hand_at_head(head, straight, (XrVector3f){.20f, 1.7f, 0}) ||
        vr_controls_hand_at_head(head, straight, (XrVector3f){.05f, 1.5f, .20f}) ||
        vr_controls_hand_at_head(head, straight, (XrVector3f){.05f, 1.5f, -.20f}) ||
        vr_controls_hand_at_head(head, straight, (XrVector3f){NAN, 1.5f, 0}) ||
        !vr_controls_hand_at_head(head, turned, (XrVector3f){0, 1.5f, -.20f}) ||
        vr_controls_hand_at_head(head, turned, (XrVector3f){.20f, 1.5f, 0}))
        return false;
    VrSupportButton state = VR_SUPPORT_WAIT_RELEASE;
    if (vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, false, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, true, 0) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, false, 1) != VR_SUPPORT_TOGGLE_LIGHT)
        return false;
    if (vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_VOICE_START ||
        vr_controls_support_button(&state, true, true, .60f) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, true, .50f) != VR_SUPPORT_VOICE_STOP ||
        vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, false, 1) != VR_SUPPORT_NONE)
        return false;
    if (vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_VOICE_START ||
        vr_controls_support_button(&state, false, true, 1) != VR_SUPPORT_VOICE_STOP ||
        vr_controls_support_button(&state, false, true, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, true, 1) != VR_SUPPORT_NONE ||
        vr_controls_support_button(&state, true, false, 1) != VR_SUPPORT_NONE)
        return false;
    return vr_controls_support_button(&state, true, true, 1) == VR_SUPPORT_VOICE_START &&
        vr_controls_support_button(&state, true, false, 1) == VR_SUPPORT_VOICE_STOP;
}

static bool viewmodel_orientation(void)
{
    float angles[3];
    const XrQuaternionf neutral = {0, 0, 0, 1};
    const float quarter = 1.57079632679f, half_sqrt2 = .70710678118f;
    if (!vr_controls_viewmodel_angles(neutral, NULL, quarter, angles) ||
        fabsf(angles[0]) > .01f || fabsf(angles[1] - 90) > .01f ||
        fabsf(angles[2]) > .01f) return false;

    XrVector3f brace = {-1, 1, 0};
    if (!vr_controls_viewmodel_angles(neutral, &brace, 0, angles) ||
        fabsf(angles[0] - 45) > .01f || fabsf(angles[1] - 90) > .01f)
        return false;
    float shot[3];
    if (!vr_controls_aim_angles(neutral, &brace, 0, shot) ||
        fabsf(shot[0] + angles[0]) > .01f || fabsf(shot[1] - angles[1]) > .01f)
        return false;
    XrQuaternionf rolled = {0, 0, half_sqrt2, half_sqrt2};
    if (!vr_controls_viewmodel_angles(rolled, NULL, 0, angles) ||
        fabsf(angles[0]) > .01f || fabsf(angles[1]) > .01f ||
        fabsf(angles[2] + 90) > .01f) return false;
    XrQuaternionf raised = {half_sqrt2, 0, 0, half_sqrt2};
    if (!vr_controls_viewmodel_angles(raised, NULL, 0, angles) ||
        fabsf(angles[0] - 90) > .01f || !isfinite(angles[1]) || !isfinite(angles[2]))
        return false;
    brace.x = NAN;
    return !vr_controls_viewmodel_angles(neutral, &brace, 0, angles) &&
        !vr_controls_aim_angles(neutral, &brace, 0, shot) &&
        !vr_controls_aim_angles(neutral, NULL, NAN, shot) &&
        !vr_controls_aim_angles((XrQuaternionf){0}, NULL, 0, shot);
}

static bool weapon_calibration(void)
{
    const XrQuaternionf neutral = {0, 0, 0, 1};
    const XrVector3f brace = {-1, 1, 0};
    float shot[3], model[3];
    if (!vr_controls_weapon_angles(neutral, &brace, -20, shot) ||
        fabsf(shot[0] + 65) > .01f || fabsf(shot[1] - 90) > .01f)
        return false;
    float origin[3] = {0};
    vr_controls_mount_viewmodel(origin, model, shot, (float[3]){0}, false);
    if (model[0] != -shot[0] || model[1] != shot[1] || model[2] != shot[2] ||
        origin[0] || origin[1] || origin[2])
        return false;
    if (!vr_controls_weapon_angles(neutral, &(const XrVector3f){0, 1, -1}, -45, shot) ||
        shot[0] != -89 || vr_controls_weapon_angles(neutral, NULL, NAN, shot))
        return false;

    const float yaw[3] = {0, 90, 0}, offset[] = {10, 5, -5};
    float right_hand[3] = {1, 2, 3}, left_hand[3] = {1, 2, 3};
    vr_controls_mount_viewmodel(right_hand, model, yaw, offset, false);
    vr_controls_mount_viewmodel(left_hand, model, yaw, offset, true);
    return fabsf(right_hand[0] - 3) < .01f && fabsf(left_hand[0] + 1) < .01f &&
        fabsf(right_hand[1] - 6) < .01f && fabsf(left_hand[1] - 6) < .01f &&
        fabsf(right_hand[2] - 1) < .01f && fabsf(left_hand[2] - 1) < .01f;
}

static bool camera_recoil(void)
{
    const float quarter = 1.57079632679f, half_sqrt2 = .70710678118f;
    const XrQuaternionf rolled = {0, 0, half_sqrt2, half_sqrt2};
    const float predicted[3] = {-5, 3, 1}, event[3] = {-2, 4, NAN};
    float punch[3], eye_angles[3], aim_angles[3];

    vr_controls_camera_punch(punch, false, predicted, event);
    if (!vr_controls_eye_angles(rolled, quarter, punch, eye_angles) ||
        !vr_controls_aim_angles(rolled, NULL, quarter, aim_angles))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (eye_angles[i] != aim_angles[i]) return false;

    vr_controls_camera_punch(punch, true, predicted, event);
    return vr_controls_eye_angles(rolled, quarter, punch, eye_angles) &&
        fabsf(eye_angles[0] + 7) < .01f &&
        fabsf(eye_angles[1] - 97) < .01f &&
        fabsf(eye_angles[2] + 90) < .01f &&
        fabsf(aim_angles[1] - 90) < .01f;
}

static bool one_hand_controls(void)
{
    VrOneHandInput input = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true};
    VrOneHandActions actions = vr_controls_one_hand(&input, &hand, false, 100);
    if (actions.speed != 240 || actions.jump || actions.duck || actions.secondary) return false;

    hand.stick_click = true;
    actions = vr_controls_one_hand(&input, &hand, false, 110);
    if (!actions.jump || actions.duck || actions.use) return false;
    actions = vr_controls_one_hand(&input, &hand, false, 360);
    if (!actions.jump || !actions.duck) return false;
    actions = vr_controls_one_hand(&input, &hand, true, 361);
    if (actions.jump || actions.duck || actions.use || actions.speed) return false;

    hand.stick_click = false;
    hand.primary = hand.secondary = true;
    actions = vr_controls_one_hand(&input, &hand, true, 370);
    if (actions.secondary || actions.speed) return false;
    hand.primary = false;
    hand.stick.y = .9f;
    actions = vr_controls_one_hand(&input, &hand, true, 380);
    if (!actions.inventory || strcmp(actions.inventory, "invprev") || actions.speed) return false;
    actions = vr_controls_one_hand(&input, &hand, true, 381);
    if (actions.inventory || actions.speed) return false;
    hand.stick_click = true;
    actions = vr_controls_one_hand(&input, &hand, true, 390);
    if (!actions.use || actions.jump || actions.inventory) return false;

    actions = vr_controls_one_hand(&input, &hand, false, 400);
    if (actions.speed || actions.jump || actions.duck || actions.secondary || actions.use) return false;
    hand.stick_click = hand.secondary = false;
    hand.stick.y = 0;
    if (vr_controls_one_hand(&input, &hand, false, 410).speed != 400) return false;
    hand.stick_click = true;
    actions = vr_controls_one_hand(&input, &hand, false, 420);
    if (actions.jump || !actions.duck) return false;
    actions = vr_controls_one_hand(&input, &hand, false, 670);
    if (!actions.jump || !actions.duck) return false;

    vr_controls_one_hand(&input, NULL, false, 680);
    hand.primary = hand.secondary = true;
    hand.stick.y = .9f;
    actions = vr_controls_one_hand(&input, &hand, false, 690);
    if (actions.speed || actions.jump || actions.duck || actions.secondary) return false;
    hand.primary = hand.secondary = hand.stick_click = false;
    hand.stick.y = 0;
    vr_controls_one_hand(&input, &hand, false, 700);
    hand.secondary = true;
    return vr_controls_one_hand(&input, &hand, false, 710).secondary;
}

static bool one_hand_crouch_release(void)
{
    VrOneHandInput input = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true, .buttons_ready = 1u << VR_PRIMARY};
    hand.primary = true;
    if (vr_controls_one_hand(&input, &hand, false, 10).duck) return false;
    hand.primary = false;
    if (!vr_controls_one_hand(&input, &hand, false, 20).duck) return false;
    hand.primary = true;
    if (!vr_controls_one_hand(&input, &hand, false, 30).duck) return false;
    hand.primary = false;
    if (vr_controls_one_hand(&input, &hand, false, 40).duck) return false;

    hand.primary = true;
    if (vr_controls_one_hand(&input, &hand, false, 50).duck) return false;
    /* Adding grip can change the primary button's role before release. */
    if (vr_controls_one_hand(&input, &hand, true, 260).duck) return false;
    hand.primary = false;
    if (vr_controls_one_hand(&input, &hand, false, 270).duck) return false;

    hand.primary = true;
    vr_controls_one_hand(&input, &hand, false, 280);
    hand.primary = false;
    hand.buttons_ready = 0;
    if (vr_controls_one_hand(&input, &hand, false, 290).duck) return false;
    hand.buttons_ready = 1u << VR_PRIMARY;
    if (vr_controls_one_hand(&input, &hand, false, 300).duck) return false;

    hand.primary = true;
    vr_controls_one_hand(&input, &hand, false, 310);
    vr_controls_one_hand(&input, NULL, false, 320);
    if (vr_controls_one_hand(&input, &hand, false, 330).duck) return false;
    hand.primary = false;
    if (vr_controls_one_hand(&input, &hand, false, 340).duck) return false;

    hand.primary = hand.stick_click = true;
    VrOneHandActions actions = vr_controls_one_hand(&input, &hand, false, 350);
    if (!actions.jump || actions.duck) return false;
    hand.primary = hand.stick_click = false;
    return !vr_controls_one_hand(&input, &hand, false, 360).duck;
}

static bool one_hand_support(void)
{
    VrOneHandInput input = {0};
    VrHand hand = {.aim_valid = true, .grip_valid = true, .stick_active = true, .stick.x = .9f};
    if (vr_controls_one_hand(&input, &hand, true, 0).flashlight) return false;
    hand.stick.x = 0;
    vr_controls_one_hand(&input, &hand, true, 10);
    hand.stick.x = .9f;
    if (!vr_controls_one_hand(&input, &hand, true, 20).flashlight ||
        vr_controls_one_hand(&input, &hand, true, 30).flashlight) return false;
    hand.stick.x = -.9f;
    if (vr_controls_one_hand(&input, &hand, true, 40).voice) return false;
    hand.stick.x = 0;
    vr_controls_one_hand(&input, &hand, true, 50);
    hand.stick.x = -.9f;
    if (!vr_controls_one_hand(&input, &hand, true, 60).voice) return false;
    hand.stick.x = -.4f;
    if (!vr_controls_one_hand(&input, &hand, true, 70).voice ||
        vr_controls_one_hand(&input, NULL, false, 80).voice) return false;
    hand.stick.x = -.9f;
    if (vr_controls_one_hand(&input, &hand, true, 90).voice) return false;
    hand.stick.x = 0;
    vr_controls_one_hand(&input, &hand, true, 100);
    hand.trigger = 1;
    hand.stick.x = -.9f;
    if (vr_controls_one_hand(&input, &hand, true, 110).voice) return false;
    hand.trigger = 0;
    if (vr_controls_one_hand(&input, &hand, true, 120).voice) return false;
    hand.stick_is_trackpad = true;
    hand.stick.x = 0;
    vr_controls_one_hand(&input, &hand, true, 130);
    hand.stick.x = .9f;
    if (vr_controls_one_hand(&input, &hand, true, 140).flashlight) return false;
    hand.stick = (XrVector2f){0};
    vr_controls_one_hand(&input, &hand, true, 150);
    hand.stick.y = .9f;
    return vr_controls_one_hand(&input, &hand, true, 160).inventory != NULL;
}

/* A downward diagonal opens the weapon grid and stays out of weapon cycling. */
static bool pico_g3_grid(void)
{
    VrGriplessMenu state = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true, .buttons_ready = 1u << VR_MENU};
    vr_controls_gripless_menu(&state, &hand, 0);
    hand.menu = true;
    if (vr_controls_gripless_menu(&state, &hand, 10).grid) return false;
    for (int side = -1; side <= 1; side += 2) {
        hand.stick = (XrVector2f){.7f * side, -.7f};
        VrGriplessActions open = vr_controls_gripless_menu(&state, &hand, 20);
        if (!open.grid || !open.stick_consumed || open.voice || open.scoreboard) return false;
        hand.stick = (XrVector2f){0, -1};
        VrGriplessActions slid = vr_controls_gripless_menu(&state, &hand, 30);
        if (slid.grid || !slid.stick_consumed) return false;
        hand.stick = (XrVector2f){0};
        if (vr_controls_gripless_menu(&state, &hand, 40).stick_consumed) return false;
    }
    hand.stick = (XrVector2f){0, -1};
    if (vr_controls_gripless_menu(&state, &hand, 50).stick_consumed) return false;
    hand.stick = (XrVector2f){0};
    hand.menu = false;
    return !vr_controls_gripless_menu(&state, &hand, 60).shortcut;
}

static bool pico_g3_menu(void)
{
    VrGriplessMenu state = {0};
    VrHand hand = {.aim_valid = true, .stick_active = true, .buttons_ready = 1u << VR_MENU};
    vr_controls_gripless_menu(&state, &hand, 0);
    hand.menu = true;
    VrGriplessActions press = vr_controls_gripless_menu(&state, &hand, 10);
    hand.menu = false;
    VrGriplessActions tap = vr_controls_gripless_menu(&state, &hand, 200);
    if (!press.shifted || press.shortcut || tap.shifted || tap.shortcut != VR_WAND_MENU) return false;

    hand.menu = true;
    vr_controls_gripless_menu(&state, &hand, 300);
    if (vr_controls_gripless_menu(&state, &hand, 849).shortcut ||
        vr_controls_gripless_menu(&state, &hand, 850).shortcut != VR_WAND_KEYBOARD ||
        vr_controls_gripless_menu(&state, &hand, 851).shortcut) return false;
    hand.menu = false;
    if (vr_controls_gripless_menu(&state, &hand, 900).shortcut) return false;

    hand.menu = true;
    vr_controls_gripless_menu(&state, &hand, 1000);
    hand.stick.x = 1;
    if (!vr_controls_gripless_menu(&state, &hand, 1100).shifted) return false;
    hand.stick.x = 0;
    hand.menu = false;
    if (vr_controls_gripless_menu(&state, &hand, 1600).shortcut) return false;

    hand.menu = true;
    vr_controls_gripless_menu(&state, &hand, 1700);
    hand.aim_valid = false;
    if (vr_controls_gripless_menu(&state, &hand, 1800).shifted) return false;
    hand.aim_valid = true;
    if (vr_controls_gripless_menu(&state, &hand, 2300).shifted) return false;
    hand.menu = false;
    VrGriplessActions recovered = vr_controls_gripless_menu(&state, &hand, 2400);
    return !recovered.shifted && !recovered.shortcut;
}

static bool wand_shortcuts(void)
{
    VrWandShortcut state = {0};
    VrHand hand = {.grip_valid = true, .aim_valid = true, .pad_right = true, .pad_gripped = true, .squeeze = 1,
        .buttons_ready = (1u << VR_PAD_CLICK) | (1u << VR_BUMPER)};
    if (vr_controls_wand_shortcut(&state, &hand, 100) != VR_WAND_NO_SHORTCUT) return false;
    hand.pad_right = false;
    if (vr_controls_wand_shortcut(&state, &hand, 250) != VR_WAND_MENU) return false;

    hand.pad_right = true;
    if (vr_controls_wand_shortcut(&state, &hand, 300) != VR_WAND_NO_SHORTCUT ||
        vr_controls_wand_shortcut(&state, &hand, 849) != VR_WAND_NO_SHORTCUT ||
        vr_controls_wand_shortcut(&state, &hand, 850) != VR_WAND_KEYBOARD ||
        vr_controls_wand_shortcut(&state, &hand, 900) != VR_WAND_NO_SHORTCUT) return false;
    hand.pad_right = false;
    if (vr_controls_wand_shortcut(&state, &hand, 910) != VR_WAND_NO_SHORTCUT) return false;

    hand.pad_right = true;
    vr_controls_wand_shortcut(&state, &hand, 1000);
    hand.pad_right = false;
    hand.buttons_ready = 0;
    if (vr_controls_wand_shortcut(&state, &hand, 1010) != VR_WAND_NO_SHORTCUT) return false;
    hand.pad_right = true;
    if (vr_controls_wand_shortcut(&state, &hand, 1600) != VR_WAND_NO_SHORTCUT) return false;
    hand.pad_right = false;
    hand.buttons_ready = (1u << VR_PAD_CLICK) | (1u << VR_BUMPER);
    if (vr_controls_wand_shortcut(&state, &hand, 1700) != VR_WAND_NO_SHORTCUT) return false;

    hand.pad_right = true;
    hand.pad_gripped = false;
    hand.squeeze = 0;
    vr_controls_wand_shortcut(&state, &hand, 1800);
    hand.squeeze = 1;
    if (vr_controls_wand_shortcut(&state, &hand, 2400) != VR_WAND_NO_SHORTCUT) return false;
    hand.pad_right = false;
    if (vr_controls_wand_shortcut(&state, &hand, 2410) != VR_WAND_NO_SHORTCUT) return false;

    hand.pad_left = true;
    hand.bumper = true;
    VrHand voice = vr_controls_one_hand_light(hand);
    if (!voice.secondary || voice.squeeze != 1) return false;
    hand.pad_gripped = true;
    if (vr_controls_one_hand_light(hand).secondary) return false;
    hand.pad_left = hand.pad_gripped = false;
    hand.pad_right = true;
    VrHand light = vr_controls_one_hand_light(hand);
    return light.secondary && light.squeeze == 0;
}

static bool one_hand_offhand(void)
{
    const uint32_t stick = 1u << VR_STICK_CLICK, secondary = 1u << VR_SECONDARY;
    VrHand hand = {.aim_valid = true, .buttons_ready = stick | secondary,
        .stick_click = true, .secondary = true};
    uint32_t armed = 0;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;

    hand.stick_click = hand.secondary = false;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;
    hand.stick_click = hand.secondary = true;
    if (vr_controls_one_hand_offhand(&armed, &hand) != (stick | secondary) ||
        vr_controls_one_hand_offhand(&armed, &hand)) return false;

    hand.buttons_ready = stick;
    hand.stick_click = false;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;
    hand.buttons_ready |= secondary;
    hand.stick_click = true;
    if (vr_controls_one_hand_offhand(&armed, &hand) != stick) return false;

    hand.stick_click = hand.secondary = false;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;
    hand.aim_valid = false;
    if (vr_controls_one_hand_offhand(&armed, &hand) || armed) return false;
    hand.grip_valid = true;
    hand.stick_click = hand.secondary = true;
    if (vr_controls_one_hand_offhand(&armed, &hand) ||
        vr_controls_one_hand_offhand(&armed, NULL)) return false;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;
    hand.stick_click = hand.secondary = false;
    if (vr_controls_one_hand_offhand(&armed, &hand)) return false;
    hand.secondary = true;
    return vr_controls_one_hand_offhand(&armed, &hand) == secondary;
}

static bool alternate_layouts(void)
{
    for (unsigned weapon = 0; weapon < 2; ++weapon) {
        unsigned support = 1 - weapon;
        VrHandRoles alt = vr_controls_roles(vr_controls_layout("alt"), weapon, false);
        if (alt.walk != support || alt.turn != weapon || alt.jump != weapon || !alt.jump_second ||
            alt.duck != weapon || alt.light != support || !alt.light_first) return false;
        VrHandRoles alt2 = vr_controls_roles(vr_controls_layout("alt2"), weapon, false);
        if (alt2.walk != weapon || alt2.turn != support || alt2.jump != support || !alt2.jump_second ||
            alt2.duck != support || alt2.light != weapon || !alt2.light_first) return false;
        VrHandRoles stock = vr_controls_roles(vr_controls_layout(NULL), weapon, false);
        if (stock.walk != support || stock.turn != weapon || stock.jump != weapon || stock.jump_second ||
            stock.duck != support || stock.light != support || stock.light_first) return false;
    }

    for (unsigned weapon = 0; weapon < 2; ++weapon) {
        for (VrControlLayout layout = VR_LAYOUT_DEFAULT; layout < VR_LAYOUT_ONE_HAND; ++layout) {
            VrHandRoles normal = vr_controls_roles(layout, weapon, false);
            VrHandRoles swapped = vr_controls_roles(layout, weapon, true);
            if (normal.walk != swapped.walk || normal.turn != swapped.turn || normal.light != swapped.light ||
                normal.light_first != swapped.light_first || swapped.jump != normal.duck || swapped.duck != normal.jump)
                return false;
            VrHand hands[] = {{.aim_valid = true, .grip_valid = true}, {.aim_valid = true, .grip_valid = true}};
            hands[normal.jump].primary = !normal.jump_second;
            hands[normal.jump].secondary = normal.jump_second;
            VrMovementButtons regular = vr_controls_movement_buttons(normal, hands);
            VrMovementButtons reversed = vr_controls_movement_buttons(swapped, hands);
            if (!regular.jump || regular.duck || reversed.jump || !reversed.duck) return false;
            hands[normal.jump].aim_valid = false;
            if (!vr_controls_movement_buttons(normal, hands).jump ||
                !vr_controls_movement_buttons(swapped, hands).duck) return false;
            hands[normal.jump].aim_valid = true;
            hands[normal.jump].grip_valid = false;
            if (!vr_controls_movement_buttons(normal, hands).jump ||
                !vr_controls_movement_buttons(swapped, hands).duck) return false;
            hands[normal.jump].aim_valid = hands[normal.jump].grip_valid = false;
            if (vr_controls_movement_buttons(normal, hands).jump ||
                vr_controls_movement_buttons(swapped, hands).duck) return false;
        }
    }

    VrWeaponChooser chooser = {0};
    VrChooserActions result = vr_controls_chooser(&chooser, true, true, 0);
    if (result.inventory || result.confirm) return false;
    result = vr_controls_chooser(&chooser, true, false, 0);
    if (result.blocks_turn) return false;
    result = vr_controls_chooser(&chooser, true, true, 0);
    if (!result.inventory || strcmp(result.inventory, "invprev") || !result.blocks_turn) return false;
    result = vr_controls_chooser(&chooser, true, true, -.9f);
    if (!result.inventory || strcmp(result.inventory, "invnext") || !result.blocks_turn) return false;
    if (vr_controls_chooser(&chooser, true, true, -.9f).inventory) return false;
    result = vr_controls_chooser(&chooser, true, false, -.9f);
    if (!result.confirm || !result.blocks_turn) return false;
    result = vr_controls_chooser(&chooser, true, false, 0);
    if (result.confirm || result.blocks_turn) return false;
    vr_controls_chooser(&chooser, true, true, 0);
    if (!vr_controls_chooser(&chooser, false, true, -.9f).blocks_turn) return false;
    if (vr_controls_chooser(&chooser, false, false, 0).blocks_turn) return false;
    if (vr_controls_chooser(&chooser, false, false, .9f).blocks_turn) return false;
    result = vr_controls_chooser(&chooser, true, false, 0);
    return !result.confirm && !result.blocks_turn;
}

static bool grenade_throw(void)
{
    VrGrenadeThrow state = {0};
    XrVector3f head = {0, 1.6f, 0};
    XrVector3f grip = {.12f, 1.3f, -.15f};
    XrVector3f velocity;
    XrTime time = 1000000000;
    const XrDuration frame = 20000000;
    for (int sample = 0; sample < 30; ++sample) {
        if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity))
            return false;
        time += frame;
    }
    grip.z -= .06f;
    if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity) ||
        !vr_controls_grenade_throw(&state, true, false, head, grip, NULL, time, &velocity) ||
        fabsf(velocity.z + 3.f) > .0001f ||
        vr_controls_grenade_throw(&state, true, false, head, grip, NULL, time, &velocity))
        return false;

    /* Use runtime velocity when it agrees, and fall back for impossible or opposing motion. */
    const XrVector3f reports[] = {{0, 2, -4}, {0, 2, -14}, {0, 0, 3}, {NAN, 0, 3}};
    for (unsigned report = 0; report < sizeof(reports) / sizeof(*reports); ++report) {
        for (int sample = 0; sample < 30; ++sample) {
            time += frame;
            if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity))
                return false;
        }
        time += frame;
        grip.z -= .06f;
        if (!vr_controls_grenade_throw(&state, true, false, head, grip, &reports[report], time, &velocity) ||
            fabsf(velocity.z - (report ? -3.f : -4.f)) > .0001f || velocity.y != (report ? 0.f : 2.f))
            return false;
    }

    /* A release during the pin animation leaves normal controller aim intact. */
    time += frame;
    if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity))
        return false;
    time += frame;
    grip.z -= .06f;
    if (vr_controls_grenade_throw(&state, true, false, head, grip, NULL, time, &velocity))
        return false;

    for (int sample = 0; sample < 30; ++sample) {
        time += frame;
        head.x += .03f;
        grip.x += .03f;
        if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity))
            return false;
    }
    time += frame;
    if (vr_controls_grenade_throw(&state, true, false, head, grip, NULL, time, &velocity))
        return false;

    for (int sample = 0; sample < 30; ++sample) {
        time += frame;
        if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity))
            return false;
    }
    time += frame;
    grip.z -= .06f;
    if (vr_controls_grenade_throw(&state, true, true, head, grip, NULL, time, &velocity) ||
        vr_controls_grenade_throw(&state, false, false, head, grip, NULL, time, &velocity) ||
        vr_controls_grenade_throw(&state, true, false, head, grip, NULL, time + frame, &velocity))
        return false;
    return !state.pressed;
}

static bool melee_swing(void)
{
    VrMeleeSwing state = {0};
    const XrVector3f head = {0, 1.65f, 0};
    XrVector3f grip = {.3f, 1.3f, -.4f};
    XrTime time = 1000000000;
    const XrDuration tick = 20000000;
    const int crowbar = SVENVR_WEAPON_CROWBAR;
    if (vr_controls_melee(&state, crowbar, head, grip, time)) return false;
    time += tick;
    if (vr_controls_melee(&state, crowbar, head, grip, time)) return false;
    grip.x += .03f;
    time += tick;
    if (!vr_controls_melee(&state, crowbar, head, grip, time) ||
        vr_controls_melee(&state, crowbar, head, grip, time))
        return false;
    grip.x += .03f;
    time += tick;
    if (vr_controls_melee(&state, crowbar, head, grip, time)) return false;

    /* Translating the headset and hand together does not swing the weapon. */
    XrVector3f walked = head;
    walked.x += .06f;
    grip.x += .06f;
    time += tick;
    if (vr_controls_melee(&state, crowbar, walked, grip, time) || !state.ready) return false;
    time += tick;
    grip.x += 1;
    if (vr_controls_melee(&state, crowbar, walked, grip, time) || state.ready) return false;

    const int wrench = SVENVR_WEAPON_PIPEWRENCH;
    time += tick;
    if (vr_controls_melee(&state, wrench, walked, grip, time)) return false;
    time += tick;
    if (vr_controls_melee(&state, wrench, walked, grip, time)) return false;
    time += tick;
    grip.x += .03f;
    if (vr_controls_melee(&state, wrench, walked, grip, time)) return false;
    time += tick;
    grip.x += .04f;
    if (!vr_controls_melee(&state, wrench, walked, grip, time)) return false;

    time += tick;
    if (vr_controls_melee(&state, wrench, walked, grip, time) || !state.ready) return false;
    time += 200000000;
    grip.x += .16f;
    if (vr_controls_melee(&state, wrench, walked, grip, time) || state.ready ||
        vr_controls_melee(&state, 17, walked, grip, time) || state.weapon != 0)
        return false;
    return !vr_controls_melee(&state, wrench, walked, (XrVector3f){NAN,0,0}, time) && state.time == 0;
}

static XrPath haptic_hand[2];
static XrHapticVibration vibration[2];
static unsigned pulse_count, stop_count[2];

XRAPI_ATTR XrResult XRAPI_CALL xrApplyHapticFeedback(XrSession session,
    const XrHapticActionInfo *action, const XrHapticBaseHeader *feedback)
{
    (void)session;
    if (!action->action || feedback->type != XR_TYPE_HAPTIC_VIBRATION)
        return XR_ERROR_VALIDATION_FAILURE;
    for (unsigned hand = 0; hand < 2; ++hand)
        if (action->subactionPath == haptic_hand[hand]) {
            vibration[hand] = *(const XrHapticVibration *)feedback;
            ++pulse_count;
            return XR_SUCCESS;
        }
    return XR_ERROR_PATH_UNSUPPORTED;
}

XRAPI_ATTR XrResult XRAPI_CALL xrStopHapticFeedback(XrSession session, const XrHapticActionInfo *action)
{
    (void)session;
    for (unsigned hand = 0; hand < 2; ++hand)
        if (action->action && action->subactionPath == haptic_hand[hand]) {
            ++stop_count[hand];
            return XR_SUCCESS;
        }
    return XR_ERROR_PATH_UNSUPPORTED;
}

static bool gameplay_haptics(VrControls *controls)
{
    VrHand hands[2] = {{.grip_valid = true}, {.aim_valid = true}};
    float origin[3] = {0};
    memcpy(haptic_hand, controls->hands, sizeof(haptic_hand));
    VrGameplayFeedback cue = {.shot = VrShotAutomatic};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, true, &cue, origin, 0, 0);
    if (pulse_count != 2 || vibration[0].amplitude != .75f || vibration[1].amplitude != .5f ||
        vibration[0].duration != 60000000 || vibration[1].duration != 60000000) return false;

    cue = (VrGameplayFeedback){.damage = 10, .damage_origin = {0, -100, 0}};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, false, &cue, origin, 0, 20);
    if (pulse_count != 3 || vibration[1].amplitude != 1 || vibration[1].duration != 80000000)
        return false;
    cue.damage_origin[1] = -10;
    cue.damage = 100;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 30);
    if (pulse_count != 5 || vibration[0].amplitude != 1 || vibration[1].amplitude != 1 ||
        vibration[0].duration != 500000000 || vibration[1].duration != 500000000) return false;

    cue = (VrGameplayFeedback){.shot = VrShotShotgun};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, false, &cue, origin, 0, 40);
    vr_controls_pulse(controls, XR_NULL_HANDLE, 0, 40);
    if (pulse_count != 5) return false;
    hands[1].aim_valid = false;
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, true, 50);
    if (stop_count[0] || stop_count[1] != 1) return false;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 60);
    if (pulse_count != 5) return false;
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, false, 70);
    if (stop_count[0] != 1 || stop_count[1] != 1) return false;

    vr_controls_pulse(controls, XR_NULL_HANDLE, 0, 75);
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, false, 80);
    if (pulse_count != 6 || stop_count[0] != 1) return false;
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, false, false, 85);
    if (stop_count[0] != 1 || controls->haptics[0].duration) return false;

    /* A timed pulse naturally expires across the SDL tick wrap. */
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, false, &cue, origin, 0, UINT32_MAX-100);
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, true, 30);
    if (pulse_count != 7 || vibration[0].amplitude != .9f || vibration[0].duration != 120000000 ||
        stop_count[0] != 1 || controls->haptics[0].duration) return false;

    hands[1].aim_valid = true;
    cue = (VrGameplayFeedback){.geiger_range = 600};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1000);
    if (pulse_count != 8 || vibration[1].amplitude != .04f || vibration[1].duration != 50000000) return false;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1100);
    if (pulse_count != 8) return false;
    cue.geiger_range = 28;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1100);
    if (pulse_count != 9 || vibration[1].amplitude != .95f || vibration[1].duration != 50000000) return false;
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, false, 1110);
    if (stop_count[1] != 2 || controls->geiger_pulsed) return false;
    cue.geiger_range = 1020;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1120);
    if (pulse_count != 9 || controls->geiger_pulsed) return false;

    cue = (VrGameplayFeedback){.gauss_charging = true};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, true, &cue, origin, 0, 1200);
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, true, &cue, origin, 0, 1220);
    if (pulse_count != 10 || vibration[1].amplitude != .5f ||
        vibration[1].duration != 100000000 || controls->haptics[0].duration) return false;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1260);
    if (pulse_count != 11 || controls->haptics[1].started != 1260) return false;
    cue = (VrGameplayFeedback){.shot = VrShotGauss};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 1, false, &cue, origin, 0, 1270);
    if (stop_count[1] != 3 || pulse_count != 12 || vibration[1].duration != 120000000 ||
        vibration[1].amplitude != .5f || controls->haptics[1].kind != VrHapticGameplay) return false;
    cue = (VrGameplayFeedback){.gauss_charging = true};
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, false, &cue, origin, 0, 1280);
    vr_controls_update_haptics(controls, XR_NULL_HANDLE, hands, true, false, 1290);
    return pulse_count == 13 && stop_count[0] == 2 && stop_count[1] == 4;
}

static bool read_controls(VrControls *controls, XrSession session, XrSpace space, XrTime time, VrHand hands[2])
{
    return vr_controls_read(controls, session, space, time, hands) == XR_SUCCESS;
}

static bool controller_profile_handoff(VrControls *controls)
{
    VrHand hands[2];
    unsigned changed;
    runtime_profiles[0] = 201;
    runtime_profiles[1] = 202;
    selected = squeeze_pressed = keyboard_pressed = scoreboard_pressed = pad_pressed = false;
    stick_position = (XrVector2f){0};
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed != 3 ||
        !read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands))
        return false;

    runtime_profiles[0] = 203;
    selected = squeeze_pressed = keyboard_pressed = scoreboard_pressed = true;
    stick_position = (XrVector2f){.7f, -.8f};
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed != 1 ||
        !read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) || hands[0].keyboard ||
        !hands[0].aim_valid || hands[1].trigger != 1 || hands[1].squeeze != 1 || !hands[1].scoreboard ||
        hands[0].stick_active || !hands[1].stick_active || hands[1].stick.y != -.8f)
        return false;
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed) return false;

    keyboard_active = click_active = false;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    keyboard_active = click_active = true;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].keyboard || !isnan(hands[0].trigger)) return false;

    selected = squeeze_pressed = keyboard_pressed = false;
    stick_position = (XrVector2f){0};
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    selected = squeeze_pressed = keyboard_pressed = true;
    stick_position.y = .8f;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].keyboard || hands[0].trigger != 1 || hands[0].squeeze != 1 ||
        !hands[0].stick_active || hands[0].stick.y != .8f)
        return false;

    inactive_stick_hand = 2;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) || hands[1].stick_active)
        return false;
    inactive_stick_hand = 0;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) || hands[1].stick_active ||
        !hands[0].stick_active || !hands[1].scoreboard) return false;
    touch_active = true;
    touched = false;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[1].stick_is_trackpad || !hands[1].stick_active || hands[1].stick.y != 0) return false;
    touched = true;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[1].stick_active || hands[1].stick.y != .8f) return false;
    touch_active = touched = false;

    sync_result = XR_SESSION_NOT_FOCUSED;
    if (read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[1].squeeze) || hands[0].aim_valid)
        return false;
    sync_result = XR_SUCCESS;
    return read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) &&
        isnan(hands[0].trigger) && isnan(hands[1].squeeze) && !hands[0].keyboard && !hands[1].scoreboard &&
        !hands[0].stick_active && !hands[1].stick_active;
}

static bool controller_profile_query_retry(VrControls *controls)
{
    VrHand hands[2];
    unsigned changed;
    runtime_profiles[0] = controls->vive_profile;
    selected = squeeze_pressed = keyboard_pressed = false;
    stick_position = (XrVector2f){0};
    if (!controls->vive_profile || vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS ||
        !read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) || !hands[0].stick_is_trackpad)
        return false;

    /* Lose only the event-time profile query as a controller replaces the Vive wand. */
    runtime_profiles[0] = 204;
    profile_failed_hand = controls->hands[0];
    selected = squeeze_pressed = keyboard_pressed = true;
    stick_position.y = .8f;
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed ||
        !read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].aim_valid || !hands[0].grip_valid || !isnan(hands[0].trigger) ||
        hands[0].keyboard || hands[0].stick_active || hands[1].trigger != 1 || !hands[1].stick_active)
        return false;

    profile_failed_hand = XR_NULL_PATH;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        controls->profiles[0] != runtime_profiles[0] || hands[0].stick_is_trackpad ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) || hands[0].keyboard || hands[0].stick_active ||
        hands[1].trigger != 1 || !hands[1].stick_active)
        return false;

    selected = squeeze_pressed = keyboard_pressed = false;
    stick_position = (XrVector2f){0};
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger != 0 || hands[0].squeeze != 0 || !hands[0].stick_active)
        return false;
    selected = keyboard_pressed = true;
    stick_position.y = .8f;
    return read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) &&
        hands[0].trigger == 1 && hands[0].keyboard && hands[0].stick_active && hands[0].stick.y == .8f;
}

static bool controller_profile_haptics(VrControls *controls)
{
    const VrHand hands[2] = {{.grip_valid = true}, {.grip_valid = true}};
    const float origin[3] = {0};
    const VrGameplayFeedback cue = {.shot = VrShotShotgun};
    unsigned stop_left = stop_count[0], stop_right = stop_count[1], pulses = pulse_count;
    vr_controls_gameplay_haptics(controls, XR_NULL_HANDLE, hands, 0, true, &cue, origin, 0, 2000);
    if (pulse_count != pulses + 2) return false;

    runtime_profiles[0] = 206;
    unsigned changed;
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed != 1 ||
        stop_count[0] != stop_left + 1 || stop_count[1] != stop_right ||
        controls->haptics[0].duration || controls->haptics[1].duration != 120)
        return false;
    vr_controls_pulse(controls, XR_NULL_HANDLE, 0, 2001);
    if (pulse_count != pulses + 3 || vibration[0].duration != 18000000) return false;

    profile_failed_hand = controls->hands[0];
    if (vr_controls_update_profiles(controls, XR_NULL_HANDLE, &changed) != XR_SUCCESS || changed ||
        stop_count[0] != stop_left + 2 || stop_count[1] != stop_right)
        return false;
    vr_controls_pulse(controls, XR_NULL_HANDLE, 0, 2002);
    if (pulse_count != pulses + 3) return false;
    profile_failed_hand = XR_NULL_PATH;
    VrHand recovered[2];
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, recovered)) return false;
    vr_controls_pulse(controls, XR_NULL_HANDLE, 0, 2003);
    return pulse_count == pulses + 4 && stop_count[0] == stop_left + 2 && stop_count[1] == stop_right;
}

static bool pad_position_dropout(VrControls controls)
{
    VrHand hands[2];
    sample_pose = tracked_position = true;
    click_active = pad_click_active = true;
    squeeze_pressed = false;
    touch_active = touched = false;
    pad_active = true;
    pad_pressed = false;
    stick_position = (XrVector2f){0};
    pad_position = (XrVector2f){.8f, 0};
    vr_controls_clear_input(&controls);
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    squeeze_pressed = pad_pressed = true;
    stick_position = (XrVector2f){.7f, -.6f};
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].bumper || hands[0].pad_right || hands[0].stick.x != .7f)
        return false;
    pad_active = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].bumper || hands[0].pad_right || vr_hand_button_ready(&hands[0], VR_PAD_CLICK) ||
        hands[0].stick.x != .7f)
        return false;
    pad_active = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) || hands[0].bumper)
        return false;
    pad_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    pad_active = false;
    pad_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].bumper || hands[0].pad_right || hands[0].stick.x != .7f)
        return false;

    /* A lost Vive pad position must cancel a pending menu gesture, not release it. */
    VrWandShortcut wand = {0};
    if (!controls.vive_profile) return false;
    controls.profiles[0] = controls.vive_profile;
    touch_active = touched = true;
    pad_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    pad_pressed = true;
    stick_position = (XrVector2f){.8f, 0};
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        vr_controls_wand_shortcut(&wand, &hands[0], 10) != VR_WAND_NO_SHORTCUT || !wand.pending)
        return false;
    inactive_touch_hand = 1;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].stick_is_trackpad || hands[0].stick_active || hands[0].stick.x ||
        hands[0].bumper || !hands[1].stick_active ||
        vr_controls_wand_shortcut(&wand, &hands[0], 50) != VR_WAND_NO_SHORTCUT || wand.pending)
        return false;
    inactive_touch_hand = 0;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        vr_controls_wand_shortcut(&wand, &hands[0], 60) != VR_WAND_NO_SHORTCUT)
        return false;
    pad_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick_active || !hands[1].stick_active ||
        vr_controls_wand_shortcut(&wand, &hands[0], 100) != VR_WAND_NO_SHORTCUT)
        return false;
    touched = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].stick_active || hands[0].stick.x) return false;
    touched = true;
    return read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) && hands[0].stick.x == .8f;
}

static bool controller_action_dropout(VrControls *controls)
{
    VrHand hands[2];
    VrSupportButton support = VR_SUPPORT_WAIT_RELEASE;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = false;
    pad_click_active = false;
    vr_controls_clear_input(controls);
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !vr_hand_button_ready(&hands[0], VR_SECONDARY)) return false;
    vr_controls_support_button(&support, true, hands[0].secondary, 0);
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = true;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].keyboard || !hands[0].secondary || hands[0].trigger != 1) return false;
    vr_controls_support_button(&support, true, hands[0].secondary, 0);

    keyboard_active = false;
    inactive_click_hand = inactive_secondary_hand = inactive_pose_source = 1;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        vr_hand_button_ready(&hands[0], VR_SECONDARY) || hands[0].grip_valid || !hands[0].aim_valid ||
        !hands[1].secondary || hands[1].trigger != 1 || !hands[1].grip_valid)
        return false;
    if (vr_controls_support_button(&support, vr_hand_button_ready(&hands[0], VR_SECONDARY),
        hands[0].secondary, 0) != VR_SUPPORT_NONE) return false;

    keyboard_active = true;
    inactive_click_hand = inactive_secondary_hand = inactive_pose_source = 0;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].keyboard || hands[0].secondary || vr_hand_button_ready(&hands[0], VR_SECONDARY) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) || !hands[0].grip_valid ||
        !hands[1].secondary || hands[1].trigger != 1) return false;

    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = false;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !vr_hand_button_ready(&hands[0], VR_SECONDARY)) return false;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = true;
    return read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) &&
        hands[0].keyboard && hands[0].secondary && hands[0].trigger == 1 && hands[0].squeeze == 1;
}

static bool controller_pose_dropout(VrControls *controls)
{
    VrHand hands[2];
    vr_controls_clear_input(controls);
    click_active = keyboard_active = true;
    analog_active = touch_active = pad_click_active = false;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = false;
    stick_position = (XrVector2f){0};
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return false;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = true;
    stick_position.y = .8f;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].aim_valid || !hands[0].keyboard || !hands[0].secondary ||
        hands[0].trigger != 1 || !hands[0].stick_active || !hands[1].secondary) return false;

    /* The action states stay active and held while both poses on one hand disappear. */
    untracked_hand = 1;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].grip_valid || hands[0].aim_valid || hands[0].keyboard || hands[0].secondary ||
        hands[0].buttons_ready || hands[0].stick_active || !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        !hands[1].aim_valid || !hands[1].grip_valid || !hands[1].secondary ||
        hands[1].trigger != 1 || !hands[1].stick_active) return false;

    untracked_hand = 0;
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].aim_valid || !hands[0].grip_valid || hands[0].keyboard || hands[0].secondary ||
        hands[0].stick_active || !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        !hands[1].secondary || hands[1].trigger != 1) return false;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = false;
    stick_position = (XrVector2f){0};
    if (!read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !vr_hand_button_ready(&hands[0], VR_SECONDARY) || !hands[0].stick_active) return false;
    selected = squeeze_pressed = keyboard_pressed = secondary_pressed = true;
    stick_position.y = .8f;
    return read_controls(controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) &&
        hands[0].keyboard && hands[0].secondary && hands[0].trigger == 1 &&
        hands[0].squeeze == 1 && hands[0].stick.y == .8f;
}

static bool partial_profile_bindings(void)
{
    VrControls controls = {0};
    path_count = action_count = profiles_seen = 0;
    partial_profile_fixture = true;
    XrResult result = vr_controls_create(&controls, XR_NULL_HANDLE, VR_PROFILE_REVERB | VR_PROFILE_PICO, true);
    partial_profile_fixture = false;
    return result == XR_SUCCESS && profile_valid && reverb_attempts == reverb_defaults + 3 &&
        unavailable_profile_attempts == 5 && (profiles_seen & (1u << PicoG3Profile)) &&
        reverb_defaults && reverb_retained == reverb_defaults &&
        !memcmp(reverb_accepted, reverb_expected, reverb_defaults * sizeof(*reverb_expected));
}

int main(void)
{
    if (!camera_recoil()) return 34;
    if (!weapon_calibration()) return 35;
    if (!melee_swing()) return 36;
    if (!grenade_throw()) return 56;
    VrControls controls = {0};
    if (XR_FAILED(vr_controls_create(&controls, XR_NULL_HANDLE, 0, false)) || frame_profiles ||
        !profile_valid || profiles_seen != 0x1fu)
        return 1;
    path_count = action_count = profiles_seen = 0;
    memset(&controls, 0, sizeof(controls));
    if (XR_FAILED(vr_controls_create(&controls, XR_NULL_HANDLE, VR_PROFILE_PICO, false)) || frame_profiles ||
        !profile_valid || profiles_seen != (0x1fu | (1u << 15) | (1u << 16) |
            (1u << PicoSdkUltraProfile) | (1u << PicoG3Profile)))
        return 70;
    path_count = action_count = profiles_seen = 0;
    memset(&controls, 0, sizeof(controls));
    if (XR_FAILED(vr_controls_create(&controls, XR_NULL_HANDLE, (1u << VR_PROFILE_EXTENSION_COUNT) - 1, true)) ||
        frame_profiles != 1 || !profile_valid || profiles_seen != (1u << ProfileCount) - 1)
        return 2;
    if (frame_bindings != 0x3fff) return 3;
    if (!gameplay_haptics(&controls)) return 37;
    XrExtensionProperties offered[] = {
        {.extensionName = "XR_BD_controller_interaction"},
        {.extensionName = SVENVR_FRAME_EXTENSION},
        {.extensionName = "XR_KHR_generic_controller"},
        {.extensionName = SVENVR_FRAME_EXTENSION},
        {.extensionName = "XR_IGNORED_unrelated"},
    };
    const char *enabled[VR_PROFILE_EXTENSION_COUNT];
    unsigned extensions = vr_controller_extensions(offered, sizeof(offered)/sizeof(*offered));
    if (extensions != (VR_PROFILE_FRAME | VR_PROFILE_PICO | VR_PROFILE_GENERIC) ||
        vr_controller_request(extensions, enabled) != 3 ||
        strcmp(enabled[0], SVENVR_FRAME_EXTENSION) || strcmp(enabled[1], "XR_BD_controller_interaction") ||
        strcmp(enabled[2], "XR_KHR_generic_controller"))
        return 27;

    VrAimBrace brace = {0};
    VrHand dominant = {.grip_valid = true, .aim_valid = true};
    VrHand support = {.grip_valid = true, .aim_valid = true, .squeeze = 1};
    XrVector3f aim = {0};
    support.grip.position.z = -.6f;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 4;
    support.grip.position.z = -.3f;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 5;
    support.squeeze = 0;
    vr_controls_brace_aim(&brace, &dominant, &support, &aim);
    support.squeeze = 1;
    support.grip.position.y = .2f;
    if (!vr_controls_brace_aim(&brace, &dominant, &support, &aim) ||
        aim.y != .2f || aim.z != -.3f) return 6;
    support.grip.position = (XrVector3f){0, 0, -.6f};
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 51;
    support.grip.position.z = -.3f;
    if (!vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 52;
    support.aim_valid = false;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 53;
    support.aim_valid = true;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 54;
    support.squeeze = 0;
    vr_controls_brace_aim(&brace, &dominant, &support, &aim);
    support.squeeze = 1;
    if (!vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 55;
    support.grip.position = (XrVector3f){0, 0, -.1f};
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 7;
    support.grip_valid = false;
    vr_controls_brace_aim(&brace, &dominant, &support, &aim);
    support.grip_valid = true;
    support.grip.position.z = -.3f;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 8;
    if (fallback_bindings != 0x3f) return 9;
    if (XR_FAILED(vr_controls_attach(&controls, XR_NULL_HANDLE))) return 20;
    sample_pose = tracked_position = true;
    VrHand hands[2];
    keyboard_pressed = scoreboard_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].keyboard || hands[1].keyboard || hands[0].scoreboard || !hands[1].scoreboard)
        return 38;
    keyboard_pressed = scoreboard_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].keyboard || hands[1].keyboard || hands[0].scoreboard || hands[1].scoreboard)
        return 39;
    touch_active = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x || hands[1].stick.y || hands[0].trigger || hands[1].trigger)
        return 10;
    touched = selected = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x != .5f || hands[1].stick.y != -.5f ||
        hands[0].trigger != 1 || hands[1].trigger != 1)
        return 11;
    touch_active = touched = selected = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x != .5f || hands[1].stick.y != -.5f ||
        hands[0].trigger || hands[1].trigger)
        return 12;
    if (!preflight_binding_recovery(&controls)) return 72;
    if (!weapon_gestures()) return 13;
    if (!support_face_button()) return 14;
    if (!viewmodel_orientation() || !heading_at_vertical()) return 15;
    if (!inventory_gestures() || !inventory_hold(false) || !inventory_hold(true) ||
        !inventory_confirmation()) return 16;
    if (!backpack_gestures()) return 17;
    if (!reach_use_gestures()) return 18;
    if (!one_hand_controls()) return 19;
    if (!one_hand_crouch_release()) return 71;
    if (!one_hand_support() || !one_hand_offhand()) return 49;
    if (!alternate_layouts()) return 29;
    if (!wand_shortcuts() || !pico_g3_menu() || !pico_g3_grid() || !controls.pico_g3_profile) return 30;

    if (!head_relative_pointer(&controls)) return 60;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].grip_valid || !hands[1].grip_valid || !hands[0].aim_valid || !hands[1].aim_valid ||
        hands[0].grip.position.x != 1 || hands[1].grip.position.x != 2 ||
        hands[0].aim.position.x != 3 || hands[1].aim.position.x != 4) return 21;
    sample_grip_velocity = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].grip_velocity_valid || !hands[1].grip_velocity_valid ||
        hands[0].grip_velocity.x != 1.f || hands[1].grip_velocity.x != 2.f ||
        hands[0].grip_velocity.z != -2.f || hands[1].grip_velocity.z != -2.f) return 57;
    invalid_grip_velocity = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].grip_valid || hands[0].grip_velocity_valid || !hands[1].grip_velocity_valid) return 58;
    tracked_position = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].grip_velocity_valid || hands[1].grip_velocity_valid) return 59;
    tracked_position = true;
    sample_grip_velocity = invalid_grip_velocity = false;
    located_poses = 0;
    inactive_pose_source = 3;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) || located_poses != 3 ||
        !hands[0].grip_valid || hands[0].aim_valid || !hands[1].grip_valid || !hands[1].aim_valid)
        return 40;
    inactive_pose_source = 0;
    /* A lost action space invalidates even the poses already read this frame. */
    located_poses = 0;
    pending_pose_source = 3;
    if (vr_controls_read(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) != XR_SESSION_LOSS_PENDING ||
        located_poses != 2 || hands[0].grip_valid || hands[1].grip_valid || !isnan(hands[1].trigger))
        return 61;
    pending_pose_source = 0;


    VrWeaponInput interrupted = {.grip_down = true, .fire = VR_FIRE_PRIMARY};
    click_active = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze)) return 41;
    VrWeaponActions after_loss = vr_controls_weapon(&interrupted, &hands[0], false, 50, VR_RELOAD_WINDOW_MS);
    if (after_loss.reload || after_loss.fire || !interrupted.trigger_blocked || !interrupted.grip_blocked)
        return 42;
    analog_active = true;
    analog_value = 1;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        vr_controls_weapon(&interrupted, &hands[0], false, 55, VR_RELOAD_WINDOW_MS).fire || interrupted.grip_down)
        return 43;
    analog_value = 0;
    read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands);
    if (vr_controls_weapon(&interrupted, &hands[0], false, 60, VR_RELOAD_WINDOW_MS).reload ||
        interrupted.trigger_blocked || interrupted.grip_blocked) return 44;
    click_active = true;
    selected = squeeze_pressed = true;
    analog_value = .5f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger != .5f || hands[1].squeeze != .5f) return 47;

    /* Steam Frame reports both a value and a click. Changing the source on
       one hand must not turn its held click into a new press. */
    inactive_analog_hand = 1;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        hands[1].trigger != .5f || hands[1].squeeze != .5f) return 48;
    selected = squeeze_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger || hands[0].squeeze) return 62;
    selected = squeeze_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger != 1 || hands[0].squeeze != 1 || hands[1].squeeze != .5f) return 63;

    inactive_analog_hand = 0;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) || hands[1].squeeze != .5f) return 64;
    analog_value = 0;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger || hands[0].squeeze) return 65;
    analog_value = .6f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger != .6f || hands[0].squeeze != .6f) return 66;
    /* A neutral value from a different input source does not prove the
       held grip ended. Clear the weapon state before accepting that source. */
    VrWeaponInput handoff = {0};
    analog_value = .9f;
    selected = squeeze_pressed = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        vr_controls_weapon(&handoff, &hands[0], false, 100, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY ||
        !handoff.grip_down) return 110;
    inactive_analog_hand = 1;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return 111;
    VrWeaponActions action = vr_controls_weapon(&handoff, &hands[0], false, 110, VR_RELOAD_WINDOW_MS);
    if (action.reload || action.fire || !isnan(hands[0].trigger) || !isnan(hands[0].squeeze) ||
        hands[1].trigger != .9f || hands[1].squeeze != .9f) {
        fputs("A neutral click was accepted as the release of a held analog input.\n", stderr);
        return 112;
    }
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].squeeze || hands[0].trigger) return 113;
    vr_controls_weapon(&handoff, &hands[0], false, 120, VR_RELOAD_WINDOW_MS);
    selected = squeeze_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        vr_controls_weapon(&handoff, &hands[0], false, 130, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY ||
        !handoff.grip_down) return 114;
    inactive_analog_hand = 0;
    analog_value = 0;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return 115;
    action = vr_controls_weapon(&handoff, &hands[0], false, 140, VR_RELOAD_WINDOW_MS);
    if (action.reload || action.fire || !isnan(hands[0].trigger) || !isnan(hands[0].squeeze)) {
        fputs("A neutral analog value was accepted as the release of a held click.\n", stderr);
        return 116;
    }
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].trigger || hands[0].squeeze) return 117;
    vr_controls_weapon(&handoff, &hands[0], false, 150, VR_RELOAD_WINDOW_MS);
    analog_value = .9f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        vr_controls_weapon(&handoff, &hands[0], false, 160, VR_RELOAD_WINDOW_MS).fire != VR_FIRE_PRIMARY ||
        !handoff.grip_down) return 118;
    analog_value = 0;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !vr_controls_weapon(&handoff, &hands[0], false, 170, VR_RELOAD_WINDOW_MS).reload) return 119;
    analog_active = selected = squeeze_pressed = false;

    tracked_position = false;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].grip_valid || hands[1].grip_valid || !hands[0].aim_valid || !hands[1].aim_valid) return 22;

    invalid_pose = tracked_position = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].grip_valid || hands[1].grip_valid || hands[0].aim_valid || hands[1].aim_valid) return 28;
    invalid_pose = false;
    /* Both hands must report a neutral pad after losing their poses. */
    stick_position = (XrVector2f){0};
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands)) return 76;

    touch_active = touched = true;
    stick_position = (XrVector2f){0, .8f};
    pad_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].primary || hands[0].stick.y) return 23;
    stick_position.y = -.8f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].primary || hands[0].secondary) return 24;
    vr_controls_clear_input(&controls);
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].primary || hands[0].secondary) return 25;
    pad_click_active = false;
    read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands);
    pad_click_active = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].primary || hands[0].secondary) return 45;
    pad_pressed = false;
    stick_position = (XrVector2f){0};
    read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands);
    touch_active = touched = false;
    pad_pressed = pad_active = true;
    stick_position.y = -.8f;
    pad_position.y = -.8f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].secondary || hands[0].stick.y != -.8f) return 26;

    pad_pressed = pad_active = false;
    touch_active = touched = true;
    read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands);
    pad_pressed = squeeze_pressed = true;
    stick_position = (XrVector2f){.8f, 0};
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].pad_right || !hands[0].pad_gripped || hands[0].stick.x) return 31;
    squeeze_pressed = false;
    stick_position.x = -.8f;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].pad_right || !hands[0].pad_gripped || hands[0].pad_left) return 32;
    pad_pressed = false;
    read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands);
    pad_pressed = true;
    if (!read_controls(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        !hands[0].pad_left || hands[0].pad_gripped || hands[0].pad_right) return 33;
    if (!controller_profile_handoff(&controls)) return 46;
    if (!controller_profile_query_retry(&controls)) return 73;
    if (!controller_profile_haptics(&controls)) return 74;
    if (!partial_profile_bindings()) return 75;
    profile_result = XR_ERROR_INSTANCE_LOST;
    unsigned changed;
    if (vr_controls_update_profiles(&controls, XR_NULL_HANDLE, &changed) != XR_ERROR_INSTANCE_LOST ||
        changed || !controls.release_pending[0] || !controls.release_pending[1])
        return 62;

    if (!controller_action_dropout(&controls)) return 49;
    if (!controller_pose_dropout(&controls)) {
        fputs("Held actions survived a controller pose-only tracking loss.\n", stderr);
        return 75;
    }
    return pad_position_dropout(controls) ? 0 : 50;
}
