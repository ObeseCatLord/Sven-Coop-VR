#include "windows_frame_check.h"
#include "windows_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (!vr_windows_client_supported(0x6752088d, 0x66b000, 0x10000000, 0x10072390) ||
        vr_windows_client_supported(0x6752088c, 0x66b000, 0x10000000, 0x10072390) ||
        vr_windows_client_supported(0x6752088d, 0x66c000, 0x10000000, 0x10072390) ||
        vr_windows_client_supported(0x6752088d, 0x66b000, 0x10000000, 0x10072391) ||
        vr_windows_client_supported(0x6752088d, 0x66b000, 0x10000000, 0)) return 10;
    if (argc != 2) return 1;
    bool regular = !strcmp(argv[1], "regular");
    bool defaults = !strcmp(argv[1], "defaults");
    bool overrides = !strcmp(argv[1], "overrides");
    if (!regular && !defaults && !overrides) return 1;
    const char *const names[] = {"SVENVR_OPENXR", "SVENVR_STEREO", "SVENVR_GRAPHICS", "SVENVR_VULKAN_WORLD"};
    const char *const frame[] = {"1", "1", "prefer-vulkan", "1"};
    const char *const explicit[] = {"0", "0", "opengl", "0"};
    if (_putenv_s("SVENVR_FRAME_MODE", regular ? "" : "play")) return 2;
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (_putenv_s(names[i], overrides ? explicit[i] : "")) return 2;

    if (vr_windows_frame_check()) return 3;
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        const char *actual = getenv(names[i]);
        const char *expected = overrides ? explicit[i] : frame[i];
        if (regular ? actual != NULL : !actual || strcmp(actual, expected)) {
            fprintf(stderr, "Unexpected setting for %s\n", names[i]);
            return 4;
        }
    }
    return 0;
}
