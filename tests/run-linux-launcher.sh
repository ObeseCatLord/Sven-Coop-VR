#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" ||
      -e /dev/dri || -e /dev/nvidiactl || $# != 2 ||
      $1 != /* || ! -r $1/hw.so || ! -r $1/svencoop/cl_dlls/client.so ]]; then
    printf 'Run through the isolated runner with the Sven install and optional i386 library path.\n' >&2
    exit 2
fi

game="$PWD/Sven test copy"
mkdir -p -- "$game/svencoop/cl_dlls"
ln -s -- "$1/hw.so" "$1/libSDL2-2.0.so.0" "$game/"
ln -s -- "$1/svencoop/cl_dlls/client.so" "$game/svencoop/cl_dlls/client.so"
export LD_LIBRARY_PATH="$2"

cat > launch-check.c <<'C'
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check_setting(const char *name, const char *expected)
{
    const char *value = getenv(name);
    if (strcmp(value ? value : "", expected) == 0) return 1;
    fprintf(stderr, "%s expected '%s', got '%s'\n", name, expected, value ? value : "(unset)");
    return 0;
}

int main(int argc, char **argv)
{
    if (!dlsym(RTLD_DEFAULT, "vr_desktop_swap")) {
        fputs("The launcher did not load the i386 Sven VR adapter.\n", stderr);
        return 1;
    }
    if (argc != 4 || strcmp(argv[1], "-windowed") || strcmp(argv[2], "+name") ||
        strcmp(argv[3], "SvenVR test player")) return 2;
    return !(check_setting("SteamAppId", "225840") &&
        check_setting("SVENVR_OPENXR", getenv("EXPECT_OPENXR")) &&
        check_setting("SVENVR_STEREO", getenv("EXPECT_STEREO")) &&
        check_setting("SVENVR_GRAPHICS", getenv("EXPECT_GRAPHICS")) &&
        check_setting("SVENVR_VULKAN_WORLD", getenv("EXPECT_WORLD")));
}
C
cc -m32 -Wall -Wextra launch-check.c -o "$game/svencoop_linux" -ldl
mkdir -- "$game/svenvr"
install -m 755 -- "$SVENVR_TEST_ROOT/scripts/launch-linux.sh" "$game/svenvr/"
install -m 644 -- "$SVENVR_TEST_ROOT/build-linux/libsvenvr.so" "$game/svenvr/"

for launcher in "$SVENVR_TEST_ROOT/scripts/launch-linux.sh" "$game/svenvr/launch-linux.sh"; do
    args=("$game" -windowed +name "SvenVR test player")
    EXPECT_OPENXR=1 EXPECT_STEREO=1 EXPECT_GRAPHICS= EXPECT_WORLD= "$launcher" "${args[@]}"
    EXPECT_OPENXR=1 EXPECT_STEREO=0 EXPECT_GRAPHICS= EXPECT_WORLD= \
        SVENVR_STEREO=0 "$launcher" "${args[@]}"
    EXPECT_OPENXR=0 EXPECT_STEREO=1 EXPECT_GRAPHICS= EXPECT_WORLD= \
        SVENVR_OPENXR=0 "$launcher" "${args[@]}"
    EXPECT_OPENXR=1 EXPECT_STEREO=1 EXPECT_GRAPHICS=vulkan EXPECT_WORLD=1 \
        SVENVR_GRAPHICS=vulkan SVENVR_VULKAN_WORLD=1 "$launcher" "${args[@]}"
done
printf 'Source and installed Linux launchers loaded the i386 adapter, enabled stereo, and honored overrides.\n'
