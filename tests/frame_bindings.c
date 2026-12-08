#include "controls.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

static char paths[192][XR_MAX_PATH_LENGTH];
static unsigned path_count;
static char action_names[VR_ACTION_COUNT][XR_MAX_ACTION_NAME_SIZE];
static unsigned action_count;
static unsigned frame_bindings;
static unsigned frame_profiles;
static unsigned fallback_bindings;
static bool touch_active, touched, selected;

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
        {"/user/hand/right/input/grip/pose", "grip_pose"},
        {"/user/hand/right/input/aim/pose", "aim_pose"},
        {"/user/hand/right/input/menu/click", "menu"},
        {"/user/hand/right/input/a/click", "primary"},
        {"/user/hand/right/output/haptic", "haptic"},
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
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrLocateSpace(XrSpace source, XrSpace base, XrTime time,
    XrSpaceLocation *location)
{
    (void)source;
    (void)base;
    (void)time;
    location->locationFlags = 0;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateBoolean(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateBoolean *state)
{
    (void)session;
    const char *name = action_names[(uintptr_t)info->action - 1];
    if (!strcmp(name, "trackpad_touch")) {
        state->isActive = touch_active;
        state->currentState = touched;
    }
    if (!strcmp(name, "trigger_click")) {
        state->isActive = XR_TRUE;
        state->currentState = selected;
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateVector2f(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateVector2f *state)
{
    (void)session;
    (void)info;
    state->isActive = XR_TRUE;
    state->currentState = (XrVector2f){.5f, -.5f};
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetActionStateFloat(XrSession session,
    const XrActionStateGetInfo *info, XrActionStateFloat *state)
{
    (void)session;
    (void)info;
    state->isActive = XR_FALSE;
    return XR_SUCCESS;
}

static bool weapon_gestures(void)
{
    VrWeaponInput input = {0};
    VrHand hand = {.grip_valid = true, .aim_valid = true, .squeeze = 1};
    if (vr_controls_weapon(&input, &hand, false, 0).reload) return false;
    hand.squeeze = .6f;
    if (vr_controls_weapon(&input, &hand, false, 100).reload) return false;
    hand.squeeze = 0;
    if (!vr_controls_weapon(&input, &hand, false, 199).reload ||
        vr_controls_weapon(&input, &hand, false, 200).reload) return false;

    hand.squeeze = 1;
    vr_controls_weapon(&input, &hand, false, 300);
    hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, false, 499).fire != VR_FIRE_PRIMARY ||
        vr_controls_weapon(&input, &hand, false, 500).fire != VR_FIRE_PRIMARY) return false;
    hand.trigger = 0;
    if (vr_controls_weapon(&input, &hand, false, 510).fire != VR_FIRE_NONE) return false;
    hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, false, 520).fire != VR_FIRE_SECONDARY) return false;
    hand.squeeze = 0;
    VrWeaponActions action = vr_controls_weapon(&input, &hand, false, 525);
    if (action.reload || action.fire != VR_FIRE_SECONDARY) return false;
    hand.trigger = .50f;
    if (vr_controls_weapon(&input, &hand, false, 530).fire != VR_FIRE_SECONDARY) return false;
    hand.trigger = .44f;
    if (vr_controls_weapon(&input, &hand, false, 540).fire != VR_FIRE_NONE) return false;

    hand.squeeze = hand.trigger = 1;
    if (vr_controls_weapon(&input, &hand, true, 550).fire != VR_FIRE_NONE ||
        vr_controls_weapon(&input, &hand, false, 560).fire != VR_FIRE_NONE) return false;
    hand.aim_valid = false;
    vr_controls_weapon(&input, &hand, false, 565);
    hand.aim_valid = true;
    action = vr_controls_weapon(&input, &hand, false, 570);
    if (action.reload || action.fire != VR_FIRE_NONE) return false;
    hand.squeeze = hand.trigger = 0;
    action = vr_controls_weapon(&input, &hand, false, 580);
    if (action.reload || action.fire != VR_FIRE_NONE) return false;
    hand.trigger = 1;
    return vr_controls_weapon(&input, &hand, false, 590).fire == VR_FIRE_PRIMARY;
}

static bool inventory_gestures(void)
{
    bool ready = false;
    VrHand hand = {.aim_valid = true, .stick_active = true, .stick = {0, .8f}};
    if (vr_controls_inventory_step(&ready, &hand)) return false;
    hand.stick.y = 0;
    if (vr_controls_inventory_step(&ready, &hand) || !ready) return false;
    hand.stick = (XrVector2f){.72f, .72f};
    if (vr_controls_inventory_step(&ready, &hand)) return false;
    hand.stick.x = .1f;
    const char *command = vr_controls_inventory_step(&ready, &hand);
    if (!command || strcmp(command, "invprev") || vr_controls_inventory_step(&ready, &hand)) return false;
    hand.stick.y = .42f;
    if (vr_controls_inventory_step(&ready, &hand) || ready) return false;
    hand.stick.y = -.82f;
    if (vr_controls_inventory_step(&ready, &hand)) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&ready, &hand);
    hand.stick.y = -.82f;
    command = vr_controls_inventory_step(&ready, &hand);
    if (!command || strcmp(command, "invnext")) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&ready, &hand);
    hand.stick_active = false;
    if (vr_controls_inventory_step(&ready, &hand) || ready) return false;
    hand.stick_active = true;
    hand.stick.y = -.82f;
    if (vr_controls_inventory_step(&ready, &hand)) return false;
    hand.stick.y = 0;
    vr_controls_inventory_step(&ready, &hand);
    return !vr_controls_inventory_step(&ready, NULL) && !ready;
}

static bool backpack_gestures(void)
{
    const XrVector3f head = {0, 1.7f, 0}, forward = {0, 0, -1};
    if (!vr_controls_backpack_zone(head, forward, (XrVector3f){.12f, 1.6f, .24f}) ||
        vr_controls_backpack_zone(head, forward, (XrVector3f){0, 1.6f, -.24f}) ||
        vr_controls_backpack_zone(head, forward, (XrVector3f){0, 1.7f, .41f}) ||
        vr_controls_backpack_zone(head, (XrVector3f){0, 1, 0}, (XrVector3f){0, 1.7f, .2f}))
        return false;
    VrBackpack state = {0};
    VrHand hand = {.grip_valid = true, .squeeze = 0};
    VrBackpackAction action = vr_controls_backpack(&state, &hand, true, true, true, false, 0);
    if (!action.pulse || action.command || action.consume_grip) return false;
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, true, true, false, 50);
    if (!action.command || strcmp(action.command, "weapon_crowbar") || !action.consume_grip) return false;
    action = vr_controls_backpack(&state, &hand, false, true, true, true, 100);
    if (action.command || !action.consume_grip) return false;
    hand.squeeze = 0;
    action = vr_controls_backpack(&state, &hand, false, true, true, true, 115);
    if (!action.command || strcmp(action.command, "lastinv") || !action.consume_grip) return false;
    if (vr_controls_backpack(&state, &hand, false, true, true, true, 125).command) return false;

    vr_controls_backpack(&state, &hand, true, true, true, false, 200);
    hand.squeeze = 1;
    if (!vr_controls_backpack(&state, &hand, true, true, true, false, 210).command) return false;
    hand.squeeze = 0;
    if (vr_controls_backpack(&state, &hand, false, true, true, false, 225).command) return false;
    action = vr_controls_backpack(&state, &hand, false, true, true, true, 300);
    if (!action.command || strcmp(action.command, "lastinv")) return false;

    vr_controls_backpack(&state, &hand, true, false, true, false, 400);
    hand.squeeze = 1;
    action = vr_controls_backpack(&state, &hand, true, false, true, false, 410);
    if (action.command || action.pulse || action.consume_grip) return false;
    hand.squeeze = 0;
    vr_controls_backpack(&state, &hand, true, true, true, false, 500);
    hand.squeeze = 1;
    if (!vr_controls_backpack(&state, &hand, true, true, true, false, 510).command) return false;
    vr_controls_backpack(&state, &hand, true, true, true, true, 520);
    vr_controls_backpack(&state, NULL, false, true, false, true, 530);
    action = vr_controls_backpack(&state, &hand, true, true, true, true, 1450);
    return action.command && !strcmp(action.command, "lastinv");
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

static bool support_face_button(void)
{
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

int main(void)
{
    VrControls controls = {0};
    if (XR_FAILED(vr_controls_create(&controls, XR_NULL_HANDLE, false)) || frame_profiles)
        return 1;
    path_count = action_count = 0;
    memset(&controls, 0, sizeof(controls));
    if (XR_FAILED(vr_controls_create(&controls, XR_NULL_HANDLE, true)) || frame_profiles != 1)
        return 2;
    if (frame_bindings != 0x3ff) return 3;

    VrAimBrace brace = {0};
    VrHand dominant = {.grip_valid = true}, support = {.grip_valid = true, .squeeze = 1};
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
    support.grip.position = (XrVector3f){0, 0, -.1f};
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 7;
    support.grip_valid = false;
    vr_controls_brace_aim(&brace, &dominant, &support, &aim);
    support.grip_valid = true;
    support.grip.position.z = -.3f;
    if (vr_controls_brace_aim(&brace, &dominant, &support, &aim)) return 8;
    if (fallback_bindings != 0x3f) return 9;
    VrHand hands[2];
    touch_active = true;
    if (!vr_controls_read(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x || hands[1].stick.y || hands[0].trigger || hands[1].trigger)
        return 10;
    touched = selected = true;
    if (!vr_controls_read(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x != .5f || hands[1].stick.y != -.5f ||
        hands[0].trigger != 1 || hands[1].trigger != 1)
        return 11;
    touch_active = touched = selected = false;
    if (!vr_controls_read(&controls, XR_NULL_HANDLE, XR_NULL_HANDLE, 0, hands) ||
        hands[0].stick.x != .5f || hands[1].stick.y != -.5f ||
        hands[0].trigger || hands[1].trigger)
        return 12;
    if (!weapon_gestures()) return 13;
    if (!support_face_button()) return 14;
    if (!viewmodel_orientation()) return 15;
    if (!inventory_gestures()) return 16;
    if (!backpack_gestures()) return 17;
    if (!reach_use_gestures()) return 18;
    if (!one_hand_controls()) return 19;
    return 0;
}
