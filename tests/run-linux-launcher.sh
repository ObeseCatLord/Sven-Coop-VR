#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" || -z ${DISPLAY:-} ||
      -e /dev/dri || -e /dev/nvidiactl || -z ${VK_DRIVER_FILES:-} || $VK_DRIVER_FILES == /dev/null ||
      ( $# != 3 && $# != 4 ) || $1 != /* || ! -r $1/hw.so || ! -r $1/svencoop/cl_dlls/client.so || ! -r $3 ||
      ( $# == 4 && ( $4 != /* || ! -f $4 ) ) ]]; then
    printf 'Use the isolated X11 runner with Lavapipe, the Sven install, i386 library path, Monado manifest and optional client archive.\n' >&2
    exit 2
fi

game="$PWD/Sven test \\ copy"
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
if (( $# == 4 )); then
    tar -xzf "$4" -C "$game" -- svenvr
    printf 'Staged the archived client and its bundled OpenXR loader.\n'
else
    mkdir -- "$game/svenvr"
    install -m 755 -- "$SVENVR_TEST_ROOT/scripts/launch-linux.sh" "$game/svenvr/"
    install -m 644 -- "$SVENVR_TEST_ROOT/build-linux/libsvenvr.so" "$game/svenvr/"
    install -m 755 -- "$SVENVR_TEST_ROOT/scripts/steam-entry-linux.sh" \
        "$SVENVR_TEST_ROOT/build-linux/svenvr_xr_info" "$game/svenvr/"
fi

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

entry="$game/svenvr/steam-entry-linux.sh"
EXPECT_OPENXR=1 EXPECT_STEREO=1 EXPECT_GRAPHICS= EXPECT_WORLD= \
    "$entry" -windowed +name "SvenVR test player"
EXPECT_OPENXR=1 EXPECT_STEREO=1 EXPECT_GRAPHICS=prefer-vulkan EXPECT_WORLD=1 \
    SVENVR_FRAME_MODE=play "$entry" -windowed +name "SvenVR test player"
EXPECT_OPENXR=1 EXPECT_STEREO=1 EXPECT_GRAPHICS=vulkan EXPECT_WORLD=0 \
    SVENVR_FRAME_MODE=play SVENVR_GRAPHICS=vulkan SVENVR_VULKAN_WORLD=0 \
    "$entry" -windowed +name "SvenVR test player"

export XR_RUNTIME_JSON="$3" XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1 SVENVR_FOVEATION_LEVEL=0
export SVENVR_FRAME_MODE=vulkan
log="$game/svenvr/frame-check.log"
"$entry" > preflight.txt 2>&1
if ! rg 'Submitted stereo and scope frame' "$log" ||
   ! rg -qx 'SvenVR preflight exit status: 0' "$log"; then
    tail -n 30 preflight.txt >&2
    exit 1
fi

# Use a directory in place of the log to force a write error without touching the game install.
rm -- "$log"
mkdir -- "$log"
if ! XR_RUNTIME_JSON="$PWD/missing-monado.json" "$entry" > preflight-no-log.txt 2>&1 ||
   ! rg -q 'failed \(OpenXR' preflight-no-log.txt ||
   ! rg -qx 'SvenVR preflight exit status: 1' preflight-no-log.txt; then
    cat preflight-no-log.txt >&2
    exit 1
fi
printf 'The installed Steam entry submitted stereo and scope with Monado and reported probe failures even without a writable log.\n'

cc -m32 -Wall -Wextra "$SVENVR_TEST_ROOT/tests/linux_client_abi.c" -o check-client-abi -ldl
cat > client-callbacks.c <<'C'
void Initialize(void) {}
void CL_CreateMove(void) {}
void V_CalcRefdef(void) {}
C
# Use harmless exports with and without the verified ELF ID. Loading the stock
# client directly would run its VGUI constructors outside the game engine.
readelf -n "$1/svencoop/cl_dlls/client.so" > client-notes.txt
build_id=$(awk '/Build ID:/ { print $3; exit }' client-notes.txt)
[[ -n $build_id ]]
for build in verified unknown; do
    fixture="$PWD/$build/svencoop/cl_dlls"
    mkdir -p -- "$fixture"
    client="$fixture/client.so"
    note=none
    if [[ $build == verified ]]; then note="0x$build_id"; fi
    cc -m32 -shared -Wl,--build-id="$note" client-callbacks.c -o "$client"
    LD_LIBRARY_PATH="$game/svenvr:$LD_LIBRARY_PATH" LD_PRELOAD=libsvenvr.so \
        ./check-client-abi "$client" "$build"
done
printf 'The i386 adapter wrapped callbacks with the verified client build ID and passed through a client without it.\n'

for library in svencoop/cl_dlls/client.so hw.so; do
    mv -- "$game/$library" "$game/$library.stock"
    printf 'unrecognized library\n' > "$game/$library"
    status=0
    "$game/svenvr/launch-linux.sh" "$game" > unsupported-build.txt 2>&1 || status=$?
    if [[ $status != 1 ]] ||
       ! rg -Fxq "$library does not match the verified Sven Co-op 5.26 build." unsupported-build.txt; then
        cat unsupported-build.txt >&2
        exit 1
    fi
    mv -f -- "$game/$library.stock" "$game/$library"
done
printf 'The launcher refused each unsupported game library before starting the game.\n'
