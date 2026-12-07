#include "controls.h"
#include <stdint.h>
#include <string.h>

static char paths[128][XR_MAX_PATH_LENGTH];
static unsigned path_count;
static char action_names[VR_ACTION_COUNT][XR_MAX_ACTION_NAME_SIZE];
static unsigned action_count;
static unsigned frame_bindings;
static unsigned frame_profiles;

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
    if (strcmp(paths[info->interactionProfile - 1], SVENVR_FRAME_PROFILE)) return XR_SUCCESS;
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
    return 0;
}
