#include "external_keyboard.h"
#include <SDL.h>
#include <stdlib.h>
#include <string.h>

#ifdef SVENVR_HAVE_OPENVR
#ifdef _WIN32
#undef bool /* The OpenVR C ABI declares its own one-byte bool on Windows. */
#endif
#include <openvr_capi.h>
#ifdef _WIN32
#define bool _Bool
#endif
#endif
#ifndef _WIN32
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

typedef enum { ProviderNone, ProviderWayVR, ProviderSteamVR } Provider;
static Provider current;

#ifndef _WIN32
static pid_t wayvr_child;
static uint32_t wayvr_deadline;
static bool wayvr_hide, wayvr_timed_out;

static bool spawn_wayvr(bool show)
{
    if (wayvr_child) return false;
    size_t count = 0;
    while (environ[count]) ++count;
    char **env = calloc(count+1, sizeof(*env));
    if (!env) return false;
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        if (strncmp(environ[i], "LD_PRELOAD=", 11) && strncmp(environ[i], "LD_LIBRARY_PATH=", 16))
            env[used++] = environ[i];
    }
    char *const args[] = {"wayvrctl", "window-set-visible", "kbd", show ? "1" : "0", NULL};
    pid_t child;
    int result = posix_spawnp(&child, args[0], NULL, NULL, args, env);
    free(env);
    if (result) return false;
    wayvr_child = child;
    wayvr_deadline = SDL_GetTicks() + 1500;
    wayvr_timed_out = false;
    return true;
}

static bool poll_wayvr(void)
{
    if (!wayvr_child) return true;
    int status = 0;
    pid_t child = waitpid(wayvr_child, &status, WNOHANG);
    if (child == 0 || (child < 0 && errno == EINTR)) {
        if (!wayvr_timed_out && (int32_t)(SDL_GetTicks() - wayvr_deadline) >= 0) {
            kill(wayvr_child, SIGKILL);
            wayvr_timed_out = true;
        }
        return true;
    }
    wayvr_child = 0;
    bool ok = child > 0 && !wayvr_timed_out && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (wayvr_hide) {
        wayvr_hide = false;
        if (ok) spawn_wayvr(false);
    }
    return ok;
}
#endif

#ifdef SVENVR_HAVE_OPENVR
static void *steamvr_library;
static void (*steamvr_shutdown)(void);
static struct VR_IVROverlay_FnTable *steamvr_overlay;
static struct VR_IVRSystem_FnTable *steamvr_system;
static uint64_t steamvr_token;

static void release_steamvr(void)
{
    if (steamvr_shutdown) steamvr_shutdown();
    if (steamvr_library) SDL_UnloadObject(steamvr_library);
    steamvr_shutdown = NULL;
    steamvr_library = NULL;
    steamvr_overlay = NULL;
    steamvr_system = NULL;
}

static bool open_steamvr(bool password)
{
    const char *path = getenv("SVENVR_OPENVR_LIBRARY");
#ifdef _WIN32
    const char *library = "openvr_api.dll";
#else
    const char *library = "libopenvr_api.so";
#endif
    steamvr_library = SDL_LoadObject(path && *path ? path : library);
    if (!steamvr_library) return false;
    typedef intptr_t (*VrInit)(EVRInitError *, EVRApplicationType);
    typedef intptr_t (*VrInterface)(const char *, EVRInitError *);
    VrInit init = (VrInit)SDL_LoadFunction(steamvr_library, "VR_InitInternal");
    VrInterface get_interface = (VrInterface)SDL_LoadFunction(steamvr_library, "VR_GetGenericInterface");
    void (*shutdown)(void) = (void (*)(void))SDL_LoadFunction(steamvr_library, "VR_ShutdownInternal");
    if (!init || !get_interface || !shutdown) goto fail;
    EVRInitError error;
    init(&error, EVRApplicationType_VRApplication_Overlay);
    if (error != EVRInitError_VRInitError_None) goto fail;
    steamvr_shutdown = shutdown;
    char interface[48];
    SDL_snprintf(interface, sizeof(interface), "FnTable:%s", IVROverlay_Version);
    steamvr_overlay = (void *)get_interface(interface, &error);
    if (error != EVRInitError_VRInitError_None || !steamvr_overlay) goto fail;
    SDL_snprintf(interface, sizeof(interface), "FnTable:%s", IVRSystem_Version);
    steamvr_system = (void *)get_interface(interface, &error);
    if (error != EVRInitError_VRInitError_None || !steamvr_system) goto fail;
    char label[] = "Sven Co-op VR";
    char initial[] = "";
    steamvr_token = SDL_GetPerformanceCounter() | 1u;
    if (steamvr_overlay->ShowKeyboard(password ? EGamepadTextInputMode_k_EGamepadTextInputModePassword :
        EGamepadTextInputMode_k_EGamepadTextInputModeNormal,
        EGamepadTextInputLineMode_k_EGamepadTextInputLineModeSingleLine, 0,
        label, 255, initial, steamvr_token) == EVROverlayError_VROverlayError_None)
        return true;

fail:
    release_steamvr();
    return false;
}

static VrExternalKeyboardResult poll_steamvr(char *text, size_t size)
{
    struct VREvent_t event;
    bool closed = false;
    for (unsigned i = 0; i < 32 && steamvr_system->PollNextEvent(&event, sizeof(event)); ++i) {
        if (event.eventType != EVREventType_VREvent_KeyboardDone &&
            event.eventType != EVREventType_VREvent_KeyboardClosed) continue;
        if (event.data.keyboard.uUserValue != steamvr_token) continue;
        if (event.eventType == EVREventType_VREvent_KeyboardDone) {
            if (size) {
                steamvr_overlay->GetKeyboardText(text, (uint32_t)size);
                text[size-1] = 0;
            }
            release_steamvr();
            current = ProviderNone;
            return VR_EXTERNAL_ACCEPTED;
        }
        closed = true;
    }
    if (!closed) return VR_EXTERNAL_PENDING;
    release_steamvr();
    current = ProviderNone;
    return VR_EXTERNAL_CANCELED;
}
#endif

bool vr_external_keyboard_open(const char *provider, bool password)
{
    (void)password;
    if (!provider || current != ProviderNone) return false;
#ifndef _WIN32
    if (!strcmp(provider, "wayvr") && spawn_wayvr(true)) {
        current = ProviderWayVR;
        return true;
    }
#endif
#ifdef SVENVR_HAVE_OPENVR
    if (!strcmp(provider, "steamvr") && open_steamvr(password)) {
        current = ProviderSteamVR;
        return true;
    }
#endif
    return false;
}

VrExternalKeyboardResult vr_external_keyboard_poll(char *text, size_t size)
{
    (void)text;
    (void)size;
#ifndef _WIN32
    if (!poll_wayvr() && current == ProviderWayVR) {
        current = ProviderNone;
        return VR_EXTERNAL_FAILED;
    }
#endif
#ifdef SVENVR_HAVE_OPENVR
    if (current == ProviderSteamVR) return poll_steamvr(text, size);
#endif
    return VR_EXTERNAL_PENDING;
}

void vr_external_keyboard_close(void)
{
#ifndef _WIN32
    if (current == ProviderWayVR) {
        if (wayvr_child) wayvr_hide = true;
        else spawn_wayvr(false);
    }
#endif
#ifdef SVENVR_HAVE_OPENVR
    if (current == ProviderSteamVR) {
        steamvr_overlay->HideKeyboard();
        release_steamvr();
    }
#endif
    current = ProviderNone;
}
