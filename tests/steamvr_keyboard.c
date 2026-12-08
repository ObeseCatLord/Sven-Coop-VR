#define SDL_MAIN_HANDLED
#include "external_keyboard.h"
#include <SDL.h>
#include <stdlib.h>
#include <string.h>

static int setting(const char *name, const char *value)
{
#ifdef _WIN32
    return _putenv_s(name, value);
#else
    return setenv(name, value, 1);
#endif
}

static bool open_keyboard(const char *mode, bool password)
{
    return setting("SVENVR_TEST_STEAMVR_MODE", mode) == 0 &&
        vr_external_keyboard_open("steamvr", password);
}

int main(int argc, char **argv)
{
    if (argc > 2 || setting("SVENVR_OPENVR_LIBRARY", argc == 2 ? argv[1] : "")) return 1;
    if (open_keyboard("refuse", false)) return 2;
    if (!open_keyboard("accept", true)) return 3;
    char text[64] = {0};
    if (vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_PENDING || *text) return 4;
    if (vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_ACCEPTED ||
        strcmp(text, "Co-op \xc3\xa9")) return 5;

    if (!open_keyboard("cancel", false) ||
        vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_PENDING) return 6;
    SDL_Delay(150);
    if (vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_CANCELED) return 7;
    if (!open_keyboard("quit", false) ||
        vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_FAILED) return 8;

    if (!open_keyboard("cancel", false)) return 9;
    vr_external_keyboard_close();
    return vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_PENDING;
}
