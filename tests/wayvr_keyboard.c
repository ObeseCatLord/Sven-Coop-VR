#include "external_keyboard.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char visible[] = "visible";
static const char listed[] = "listed";
static const char hidden[] = "hidden";

static bool touch(const char *file)
{
    FILE *out = fopen(file, "w");
    return out && fclose(out) == 0;
}

static bool exists(const char *file)
{
    return access(file, F_OK) == 0;
}

static int fake_wayvrctl(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "window-list") && !strcmp(argv[2], "--visible")) {
        puts("desktop");
        puts("kbd-preview");
        if (exists(visible)) {
            puts("kbd");
            if (!touch(listed)) return 1;
        }
        return 0;
    }
    if (argc != 4 || strcmp(argv[1], "window-set-visible") || strcmp(argv[2], "kbd"))
        return 1;
    if (!strcmp(argv[3], "0")) {
        unlink(visible);
        return touch(hidden) ? 0 : 1;
    }
    if (strcmp(argv[3], "1")) return 1;
    const char *mode = getenv("SVENVR_TEST_WAYVR_MODE");
    if (mode && !strcmp(mode, "hang")) SDL_Delay(10000);
    if (mode && !strcmp(mode, "missing")) return 0;
    SDL_Delay(30);
    return touch(visible) ? 0 : 1;
}

static bool wait_result(VrExternalKeyboardResult expected)
{
    for (unsigned i = 0; i < 600; ++i) {
        VrExternalKeyboardResult result = vr_external_keyboard_poll(NULL, 0);
        if (result != VR_EXTERNAL_PENDING) return result == expected;
        SDL_Delay(5);
    }
    return false;
}

static bool wait_file(const char *name)
{
    for (unsigned i = 0; i < 600; ++i) {
        if (vr_external_keyboard_poll(NULL, 0) != VR_EXTERNAL_PENDING) return false;
        if (exists(name)) return true;
        SDL_Delay(5);
    }
    return false;
}

static bool open_wayvr(void)
{
    for (unsigned i = 0; i < 600; ++i) {
        if (vr_external_keyboard_open("wayvr", false)) return true;
        vr_external_keyboard_poll(NULL, 0);
        SDL_Delay(5);
    }
    return false;
}

static int exercise(void)
{
    if (setenv("SVENVR_TEST_WAYVR_MODE", "missing", 1) ||
        !open_wayvr() || !wait_result(VR_EXTERNAL_FAILED) || !wait_file(hidden)) return 2;
    if (unsetenv("SVENVR_TEST_WAYVR_MODE") || unlink(hidden) || !open_wayvr() || !wait_file(listed))
        return 3;
    if (unlink(visible) || !wait_result(VR_EXTERNAL_DISMISSED) || exists(hidden)) return 4;

    if (!open_wayvr()) return 5;
    vr_external_keyboard_close();
    if (!wait_file(hidden) || exists(visible)) return 6;

    if (unlink(hidden) || setenv("SVENVR_TEST_WAYVR_MODE", "hang", 1) ||
        !open_wayvr() || !wait_result(VR_EXTERNAL_FAILED) || !wait_file(hidden)) return 7;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) return fake_wayvrctl(argc, argv);
    char program[4096], directory[] = "svenvr-wayvr.XXXXXX";
    ssize_t length = readlink("/proc/self/exe", program, sizeof(program)-1);
    if (length < 0 || length >= (ssize_t)sizeof(program)-1 || !mkdtemp(directory) || chdir(directory))
        return 1;
    program[length] = 0;
    if (symlink(program, "wayvrctl") || setenv("PATH", ".", 1)) return 1;
    int result = exercise();
    vr_external_keyboard_close();
    unlink("wayvrctl");
    unlink(visible);
    unlink(listed);
    unlink(hidden);
    if (chdir("..") || rmdir(directory)) return 8;
    return result;
}
