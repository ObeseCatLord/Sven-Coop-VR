#include <stdbool.h>
#ifdef _WIN32
#undef bool
#endif
#include <openvr_capi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t token;
static unsigned cursor;
static bool initialized;

static const char *mode(void)
{
    const char *setting = getenv("SVENVR_TEST_STEAMVR_MODE");
    return setting ? setting : "";
}

static EVROverlayError OPENVR_FNTABLE_CALLTYPE show(EGamepadTextInputMode input, EGamepadTextInputLineMode line,
    uint32_t flags, char *label, uint32_t length, char *initial, uint64_t user_token)
{
    bool password = !strcmp(mode(), "accept");
    if (!initialized || line != EGamepadTextInputLineMode_k_EGamepadTextInputLineModeSingleLine ||
        input != (password ? EGamepadTextInputMode_k_EGamepadTextInputModePassword :
            EGamepadTextInputMode_k_EGamepadTextInputModeNormal) ||
        flags || !*label || *initial || length != 255 || !user_token || !strcmp(mode(), "refuse"))
        return EVROverlayError_VROverlayError_RequestFailed;
    token = user_token;
    cursor = 0;
    return EVROverlayError_VROverlayError_None;
}

static uint32_t OPENVR_FNTABLE_CALLTYPE keyboard_text(char *text, uint32_t capacity)
{
    return (uint32_t)snprintf(text, capacity, "%s", "Co-op \xc3\xa9");
}

static void OPENVR_FNTABLE_CALLTYPE hide(void)
{
    token = 0;
}

static bool OPENVR_FNTABLE_CALLTYPE poll_event(struct VREvent_t *event, uint32_t size)
{
    if (!token || size != sizeof(*event)) return false;
    memset(event, 0, size);
    event->data.keyboard.uUserValue = token;
    unsigned index = cursor++;
    if (!strcmp(mode(), "quit")) {
        if (index) return false;
        event->eventType = EVREventType_VREvent_Quit;
        return true;
    }
    if (!strcmp(mode(), "accept")) {
        if (index > 33) return false;
        /* A stale Done and a current Closed arrive before the current Done. */
        if (index == 0 || index == 33) {
            event->eventType = EVREventType_VREvent_KeyboardDone;
            if (index == 0) event->data.keyboard.uUserValue ^= 1u;
        } else if (index == 1) {
            event->eventType = EVREventType_VREvent_KeyboardClosed;
        }
        return true;
    }
    if (index) return false;
    event->eventType = EVREventType_VREvent_KeyboardClosed;
    return true;
}

static struct VR_IVROverlay_FnTable overlay = {
    .ShowKeyboard = show, .GetKeyboardText = keyboard_text, .HideKeyboard = hide,
};
static struct VR_IVRSystem_FnTable system_api = {.PollNextEvent = poll_event};

uint32_t VR_InitInternal(EVRInitError *error, EVRApplicationType type)
{
    initialized = type == EVRApplicationType_VRApplication_Overlay;
    *error = initialized ? EVRInitError_VRInitError_None : EVRInitError_VRInitError_Unknown;
    return initialized;
}

void *VR_GetGenericInterface(const char *name, EVRInitError *error)
{
    if (initialized && !strncmp(name, "FnTable:", 8)) {
        *error = EVRInitError_VRInitError_None;
        if (!strcmp(name+8, IVROverlay_Version)) return &overlay;
        if (!strcmp(name+8, IVRSystem_Version)) return &system_api;
    }
    *error = EVRInitError_VRInitError_Init_InterfaceNotFound;
    return NULL;
}

void VR_ShutdownInternal(void)
{
    initialized = false;
    token = 0;
}
