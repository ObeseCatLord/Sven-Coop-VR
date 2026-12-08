#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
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
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

typedef enum { ProviderNone, ProviderWayVR, ProviderSteamVR } Provider;
static Provider current;

#ifndef _WIN32
typedef enum { WayVRShow, WayVRHide, WayVRList } WayVRRequest;
enum { WayVRTimeout = 1500, WayVRRetry = 150, WayVRRefresh = 750 };
static pid_t wayvr_child;
static WayVRRequest wayvr_request;
static int wayvr_output = -1;
static unsigned wayvr_match;
static uint32_t wayvr_deadline, wayvr_opened_at, wayvr_next_query;
static bool wayvr_hide, wayvr_timed_out, wayvr_listed, wayvr_verified;

static bool spawn_wayvr(WayVRRequest request)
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
    char *const visibility[] = {"wayvrctl", "window-set-visible", "kbd",
        request == WayVRShow ? "1" : "0", NULL};
    char *const list[] = {"wayvrctl", "window-list", "--visible", NULL};
    int fds[2] = {-1, -1};
    posix_spawn_file_actions_t actions;
    int result = posix_spawn_file_actions_init(&actions);
    pid_t child;
    if (!result) {
        if (request == WayVRList) {
            int nonblocking = 1;
            if (pipe2(fds, O_CLOEXEC) || ioctl(fds[0], FIONBIO, &nonblocking) == -1)
                result = errno;
            else
                result = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
        }
        if (!result) result = posix_spawnp(&child, "wayvrctl", &actions, NULL,
            request == WayVRList ? list : visibility, env);
        posix_spawn_file_actions_destroy(&actions);
    }
    free(env);
    if (fds[1] >= 0) close(fds[1]);
    if (result) {
        if (fds[0] >= 0) close(fds[0]);
        return false;
    }
    wayvr_child = child;
    wayvr_request = request;
    wayvr_output = fds[0];
    wayvr_match = 0;
    wayvr_listed = wayvr_timed_out = false;
    wayvr_deadline = SDL_GetTicks() + WayVRTimeout;
    return true;
}

static void read_wayvr(void)
{
    if (wayvr_output < 0) return;
    static const char keyboard[] = "kbd";
    char output[1024];
    for (unsigned batch = 0; batch < 4; ++batch) {
        ssize_t length = read(wayvr_output, output, sizeof(output));
        if (length <= 0) break;
        for (ssize_t i = 0; i < length; ++i) {
            if (output[i] == '\n') {
                wayvr_listed |= wayvr_match == sizeof(keyboard)-1;
                wayvr_match = 0;
            } else if (wayvr_match < sizeof(keyboard)-1 && output[i] == keyboard[wayvr_match]) {
                ++wayvr_match;
            } else {
                wayvr_match = sizeof(keyboard);
            }
        }
    }
}

static VrExternalKeyboardResult wayvr_unavailable(void)
{
    current = ProviderNone;
    spawn_wayvr(WayVRHide);
    return VR_EXTERNAL_FAILED;
}

static VrExternalKeyboardResult poll_wayvr(void)
{
    uint32_t now = SDL_GetTicks();
    if (!wayvr_child) {
        if (current == ProviderWayVR && (int32_t)(now - wayvr_next_query) >= 0 && !spawn_wayvr(WayVRList))
            return wayvr_unavailable();
        return VR_EXTERNAL_PENDING;
    }
    read_wayvr();
    int status = 0;
    pid_t child = waitpid(wayvr_child, &status, WNOHANG);
    if (child == 0 || (child < 0 && errno == EINTR)) {
        if (!wayvr_timed_out && (int32_t)(now - wayvr_deadline) >= 0) {
            kill(wayvr_child, SIGKILL);
            wayvr_timed_out = true;
        }
        return VR_EXTERNAL_PENDING;
    }
    read_wayvr();
    if (wayvr_output >= 0) close(wayvr_output);
    wayvr_output = -1;
    wayvr_child = 0;
    if (wayvr_hide) {
        wayvr_hide = false;
        spawn_wayvr(WayVRHide);
    }
    if (current != ProviderWayVR) return VR_EXTERNAL_PENDING;
    if (child < 0 || wayvr_timed_out || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return wayvr_unavailable();
    if (wayvr_request == WayVRShow) {
        wayvr_opened_at = wayvr_next_query = now;
    } else if (wayvr_listed) {
        wayvr_verified = true;
        wayvr_next_query = now + WayVRRefresh;
    } else if (wayvr_verified) {
        current = ProviderNone;
        return VR_EXTERNAL_DISMISSED;
    } else if (now - wayvr_opened_at >= WayVRTimeout) {
        return wayvr_unavailable();
    } else {
        wayvr_next_query = now + WayVRRetry;
    }
    return VR_EXTERNAL_PENDING;
}
#endif

#ifdef SVENVR_HAVE_OPENVR
static void *steamvr_library;
static void (*steamvr_shutdown)(void);
static struct VR_IVROverlay_FnTable *steamvr_overlay;
static struct VR_IVRSystem_FnTable *steamvr_system;
static uint64_t steamvr_token;
static uint32_t steamvr_closed_at;
static bool steamvr_closed;
enum { SteamVRCloseGraceMs = 120 };

static void release_steamvr(void)
{
    if (steamvr_shutdown) steamvr_shutdown();
    if (steamvr_library) SDL_UnloadObject(steamvr_library);
    steamvr_shutdown = NULL;
    steamvr_library = NULL;
    steamvr_overlay = NULL;
    steamvr_system = NULL;
    steamvr_closed = false;
}

static bool open_steamvr(bool password)
{
    const char *path = getenv("SVENVR_OPENVR_LIBRARY");
#ifdef _WIN32
    const char *library = "openvr_api.dll";
#else
    const char *library = "libopenvr_api.so";
#endif
    if (path && *path) steamvr_library = SDL_LoadObject(path);
    else {
#ifdef _WIN32
        steamvr_library = SDL_LoadObject("svenvr_openvr_api.dll");
#endif
        if (!steamvr_library) steamvr_library = SDL_LoadObject(library);
    }
    if (!steamvr_library) return false;
    typedef uint32_t (*VrInit)(EVRInitError *, EVRApplicationType);
    typedef void *(*VrInterface)(const char *, EVRInitError *);
    VrInit init = (VrInit)SDL_LoadFunction(steamvr_library, "VR_InitInternal");
    VrInterface get_interface = (VrInterface)SDL_LoadFunction(steamvr_library, "VR_GetGenericInterface");
    void (*shutdown)(void) = (void (*)(void))SDL_LoadFunction(steamvr_library, "VR_ShutdownInternal");
    if (!init || !get_interface || !shutdown) goto fail;
    EVRInitError error = EVRInitError_VRInitError_Unknown;
    init(&error, EVRApplicationType_VRApplication_Overlay);
    if (error != EVRInitError_VRInitError_None) goto fail;
    steamvr_shutdown = shutdown;
    char interface[48];
    SDL_snprintf(interface, sizeof(interface), "FnTable:%s", IVROverlay_Version);
    steamvr_overlay = get_interface(interface, &error);
    if (error != EVRInitError_VRInitError_None || !steamvr_overlay) goto fail;
    SDL_snprintf(interface, sizeof(interface), "FnTable:%s", IVRSystem_Version);
    steamvr_system = get_interface(interface, &error);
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
    for (unsigned i = 0; i < 32 && steamvr_system->PollNextEvent(&event, sizeof(event)); ++i) {
        if (event.eventType == EVREventType_VREvent_Quit) {
            release_steamvr();
            current = ProviderNone;
            return VR_EXTERNAL_FAILED;
        }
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
        if (!steamvr_closed) {
            steamvr_closed = true;
            steamvr_closed_at = SDL_GetTicks();
        }
    }
    /* A close can be dequeued before Done when the event queue spans frames. */
    if (!steamvr_closed || SDL_GetTicks() - steamvr_closed_at < SteamVRCloseGraceMs)
        return VR_EXTERNAL_PENDING;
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
    if (!strcmp(provider, "wayvr") && spawn_wayvr(WayVRShow)) {
        current = ProviderWayVR;
        wayvr_verified = false;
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
    VrExternalKeyboardResult wayvr = poll_wayvr();
    if (wayvr != VR_EXTERNAL_PENDING) return wayvr;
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
        else spawn_wayvr(WayVRHide);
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
