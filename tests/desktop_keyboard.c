#define _POSIX_C_SOURCE 200809L
#include "desktop_adapter.h"
#include "external_keyboard.h"
#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char first_window, second_window;
static bool focused = true, shortcut, open;
static VrExternalKeyboardResult provider_result;
static unsigned opens, closes, completions, text_events, unexpected_events, stock_disconnects;
static Uint32 text_window;

Uint32 SDLCALL SDL_GetWindowID(SDL_Window *window)
{
    if (window == (SDL_Window *)&first_window) return 1;
    return window == (SDL_Window *)&second_window ? 2 : 0;
}

void SDLCALL SDL_GetVersion(SDL_version *version)
{
    *version = (SDL_version){2, 0, 26};
}

int SDLCALL SDL_PushEvent(SDL_Event *event)
{
    if (event->type == SDL_TEXTINPUT && !strcmp(event->text.text, "foo")) {
        ++text_events;
        text_window = event->text.windowID;
    } else ++unexpected_events;
    return 1;
}

bool vr_session_create(VrSession *vr)
{
    (void)vr;
    return true;
}

bool vr_begin_frame(VrSession *vr)
{
    vr->focused = focused;
    vr->render = true;
    vr->hands[0].keyboard = shortcut && focused;
    return true;
}

bool vr_external_keyboard_open(const char *provider, bool password)
{
    if (!provider || (strcmp(provider, "steamvr") && strcmp(provider, "wayvr")) || !password || open)
        return false;
    open = true;
    provider_result = VR_EXTERNAL_PENDING;
    ++opens;
    return true;
}

VrExternalKeyboardResult vr_external_keyboard_poll(char *text, size_t size)
{
    if (!open || provider_result == VR_EXTERNAL_PENDING) return VR_EXTERNAL_PENDING;
    if (provider_result == VR_EXTERNAL_ACCEPTED && size) snprintf(text, size, "foo");
    ++completions;
    open = false;
    return provider_result;
}

void vr_external_keyboard_close(void)
{
    if (open) ++closes;
    open = false;
}

static void swap(SDL_Window *window) { (void)window; }
static void stock_disconnect(void) { ++stock_disconnects; }

static void show_keyboard(SDL_Window *window)
{
    shortcut = false;
    vr_desktop_swap(window, swap);
    shortcut = true;
    vr_desktop_swap(window, swap);
    shortcut = false;
}

int main(void)
{
    if (setenv("SVENVR_OPENXR", "1", 1) || setenv("SVENVR_KEYBOARD", "steamvr", 1)) return 1;
    SDL_Window *first = (SDL_Window *)&first_window;
    SDL_Window *second = (SDL_Window *)&second_window;
    show_keyboard(first);
    if (!open || opens != 1) return 2;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(first, swap);
    if (open || completions != 1 || text_events) return 3;
    focused = true;
    vr_desktop_swap(first, swap);
    if (open || text_events != 1 || text_window != 1) return 4;
    vr_desktop_swap(first, swap);
    if (text_events != 1) return 5;

    show_keyboard(first);
    if (!open || opens != 2) return 6;
    vr_desktop_swap(second, swap);
    if (open || text_events != 1 || closes != 1) return 7;

    show_keyboard(second);
    if (!open || opens != 3) return 8;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(second, swap);
    if (open || completions != 2 || text_events != 1) return 9;
    void (*disconnect)(void) = vr_desktop_client_export("HUD_OnClientDisconnect", (void *)stock_disconnect);
    if (!disconnect) return 10;
    disconnect();
    focused = true;
    vr_desktop_swap(second, swap);
    if (open || text_events != 1 || unexpected_events || closes != 1 || stock_disconnects != 1) return 11;

    show_keyboard(second);
    if (!open || opens != 4) return 12;
    focused = false;
    provider_result = VR_EXTERNAL_ACCEPTED;
    vr_desktop_swap(second, swap);
    if (open || completions != 3 || text_events != 1) return 13;
    focused = true;
    vr_desktop_swap(first, swap);
    if (text_events != 1 || unexpected_events) return 14;

    if (setenv("SVENVR_KEYBOARD", "wayvr", 1)) return 15;
    show_keyboard(first);
    if (!open || opens != 5) return 16;
    focused = false;
    provider_result = VR_EXTERNAL_DISMISSED;
    vr_desktop_swap(first, swap);
    if (open || completions != 4 || text_events != 1 || unexpected_events) return 17;
    focused = true;
    show_keyboard(first);
    if (!open || opens != 6 || text_events != 1 || unexpected_events) return 18;
    puts("External keyboard providers kept polling during focus loss. Queued text was delivered only to the original game window and connection.");
    return 0;
}
