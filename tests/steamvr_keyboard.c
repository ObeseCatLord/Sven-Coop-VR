#include "external_keyboard.h"
#include <SDL.h>
#include <stdlib.h>
#include <string.h>

static bool open_keyboard(const char *mode, bool password)
{
    return setenv("SVENVR_TEST_STEAMVR_MODE", mode, 1) == 0 &&
        vr_external_keyboard_open("steamvr", password);
}

int main(int argc, char **argv)
{
    if (argc != 2 || setenv("SVENVR_OPENVR_LIBRARY", argv[1], 1)) return 1;
    if (open_keyboard("refuse", false)) return 2;
    if (!open_keyboard("accept", true)) return 3;
    char text[64] = {0};
    if (vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_PENDING || *text) return 4;
    if (vr_external_keyboard_poll(text, sizeof(text)) != VR_EXTERNAL_ACCEPTED ||
        strcmp(text, "Co-op Ã©")) return 5;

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
