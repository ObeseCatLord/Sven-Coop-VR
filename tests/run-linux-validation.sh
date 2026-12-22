#!/usr/bin/env bash
# Exercise the regular i386 Linux adapter with simulated Monado and software graphics.
set -euo pipefail

if [[ ( $# != 4 && $# != 6 ) || $1 != /* || ! -r $1/svencoop/maps/svencoop1.bsp ||
      $2 != /* || ! -r $2 || ( -n $3 && $3 != /* ) ||
      $4 != /* || ! -r $4/steamclient.so || ! -r ${SVENVR_LAVAPIPE_ICD:-} ||
      ( $# == 6 && ( $5 != /* || ! -r $5 || $6 != /* || ! -r $6/include/meta_api.h ) ) ]]; then
    printf 'Set SVENVR_LAVAPIPE_ICD and supply absolute paths to Sven, the i386 Monado manifest, the library search path (or ""), and the Steam sdk32 directory. Optionally append the Metamod library and source tree.\n' >&2
    exit 2
fi
project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
build="$project/build-linux"
runner="$project/scripts/run-isolated-test.sh"
tests="$project/tests"
for required in CTestTestfile.cmake libsvenvr.so svenvr_xr_info eye_mask_gl_probe vulkan_gl_probe avatar_subscription_test; do
    if [[ ! -r $build/$required ]]; then
        printf 'Build the Linux adapter and Vulkan test targets first. Missing %s.\n' "$build/$required" >&2
        exit 2
    fi
done

game=$1
runtime=$2
libraries=$3
steam_sdk=$4
engine_messages=()
if (( $# == 6 )); then
    engine_messages=(--engine-messages "$5" "$6")
fi
client_archive=()
relay_archive=()
package_dir=${SVENVR_LINUX_PACKAGE_DIR:-}
if [[ -n $package_dir ]]; then
    if [[ $package_dir != /* || ! -r $package_dir/SHA256SUMS ||
          ! -r $package_dir/svenvr-linux-i386.tar.gz || ! -r $package_dir/svenvr-pose-server.tar.gz ]]; then
        printf 'SVENVR_LINUX_PACKAGE_DIR must be an absolute path to the client and relay archives and their SHA256SUMS.\n' >&2
        exit 2
    fi
    if [[ ! -x $build/avatar_adapter_test ]]; then
        printf 'Build the Linux avatar_adapter_test target before validating a client archive.\n' >&2
        exit 2
    fi
    (cd "$package_dir" && sha256sum --strict -c SHA256SUMS)
    client_archive=("$package_dir/svenvr-linux-i386.tar.gz")
    relay_archive=(--pose-server-archive "$package_dir/svenvr-pose-server.tar.gz"
        --client-archive "${client_archive[0]}")
fi
failed=0
run() {
    local label=$1 result=0
    shift
    printf '\n%s\n' "$label"
    "$runner" "$@" || result=$?
    if (( result )); then
        printf '%s exited with %d.\n' "$label" "$result" >&2
    fi
    return "$result"
}

run 'Linux CTest suite' -- bash -ceu '
    if (( $# == 2 )); then
        tar -xzf "$2" -- svenvr
        export LD_LIBRARY_PATH="$PWD/svenvr${1:+:$1}"
        for test_binary in frame_bindings_test desktop_keyboard_test pose_console_test avatar_adapter_test; do
            ldd "$SVENVR_TEST_ROOT/build-linux/$test_binary" |
                rg -F "libsvenvr.so => $PWD/svenvr/libsvenvr.so"
        done
    fi
    cp "$SVENVR_TEST_ROOT/build-linux/CTestTestfile.cmake" .
    ctest --output-on-failure -E "^windows_"
' -- "$libraries" "${client_archive[@]}" || failed=1
run 'Regular Linux launchers and installed Steam OpenXR probe' --x11 -- \
    bash "$tests/run-linux-launcher.sh" "$game" "$libraries" "$runtime" "${client_archive[@]}" || failed=1
run 'Software OpenGL comfort mask and aim beam' --x11 -- "$build/eye_mask_gl_probe" || failed=1

run 'Simulated Monado rendering matrix' --x11 -- bash -ceu '
    export XR_RUNTIME_JSON="$1" LD_LIBRARY_PATH="$2" XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1
    export SVENVR_FOVEATION_LEVEL=0 SVENVR_PROBE_CAMERA="-2504 776 -247 180"
    map="$3/svencoop/maps/svencoop1.bsp"
    probe="$SVENVR_TEST_ROOT/build-linux/vulkan_gl_probe"
    # Resolve installed sprites, models and skies from the same location as Sven.
    cd "$3"
    check() {
        local label=$1 evidence=$2 log="$SVENVR_TEST_OUTPUT/render.log"
        shift 2
        printf "  %s\n" "$label"
        if ! "$@" > "$log" 2>&1 || ! rg "$evidence" "$log"; then
            tail -n 55 "$log" >&2
            return 1
        fi
    }
    check "Floating menu, keyboard, aim dot, HUD and captured scope" \
        "Submitted 2 Vulkan stereo frames|transparent gameplay HUD" \
        env SVENVR_PROBE_WEAPON_GRID=1 "$probe"
    check "Scripted camera fades and retained view" "Verified cinema fade" \
        env SVENVR_PROBE_CINEMA=1 "$probe"
    check "Default OpenGL XR and fallback from Vulkan rejection" \
        "default OpenXR session opened OpenGL|OpenGL skipped missing color|Vulkan rejection fell back to OpenGL stereo" \
        env SVENVR_PROBE_GRAPHICS_FALLBACK=1 "$probe"
    check "Tracked gloves in OpenGL stereo" "Submitted both OpenGL eyes with textured gloves" \
        env SVENVR_PROBE_GL_HANDS=1 "$probe"
    check "Stock flashlight prop in OpenGL stereo" "Submitted both OpenGL eyes with Sven.s textured flashlight prop" \
        env SVENVR_PROBE_GL_FLASHLIGHT=1 "$probe"
    check "Default OpenGL HUD in both eyes" "submitted one head-relative HUD for both eyes" \
        env SVENVR_PROBE_GL_HUD=1 "$probe"
    check "Late eye and menu images keep the last picture" "repeated its previous projection|kept the previous panel" \
        env SVENVR_PROBE_EYE_WAIT_RECOVERY=1 "$probe"
    check "OpenGL wrist HUD, head-relative fallback and scope priority" "OpenGL stereo submitted both wrist HUDs" \
        env SVENVR_PROBE_GL_WRIST_HUD=1 "$probe"
    check "CPU transfer from a multisampled sRGB framebuffer" "OpenGL capture source uses 4 samples" \
        env SVENVR_PROBE_MSAA=srgb "$probe"
    check "Wide monitor view beside the VR scope" "window retained its wide view" \
        env SVENVR_PROBE_SCOPE_MIRROR=1 "$probe"
    check "Wide monitor view with a multisampled scope source" "wide view after scope capture from a four-sample framebuffer" \
        env SVENVR_PROBE_SCOPE_MIRROR=1 SVENVR_PROBE_MSAA=srgb "$probe"
    check "OpenXR session restart" "Recreated the OpenXR session" \
        env SVENVR_PROBE_RESTART=1 "$probe"
    check "Controller-poll session loss" "ended an empty frame without acquiring" \
        env SVENVR_PROBE_INPUT_SESSION_LOSS=1 "$probe"
    check "Native stereo, wrist weapon grid, depth and scope" \
        "Submitted the weapon grid with native|accepted paired native color and depth" \
        env SVENVR_PROBE_AIM_DOT=1 SVENVR_DEPTH_COMPOSITION=1 SVENVR_PROBE_DEPTH=1 SVENVR_PROBE_NATIVE_SCOPE=1 \
        SVENVR_PROBE_NATIVE_GRID=1 "$probe" "$map"
    check "Depth refusal and color-only recovery" "Recovered color-only stereo" \
        env SVENVR_DEPTH_COMPOSITION=1 SVENVR_PROBE_DEPTH=1 SVENVR_PROBE_REJECT_DEPTH=1 \
        SVENVR_PROBE_NATIVE_SCOPE=1 "$probe" "$map"
    check "Picture-in-picture pixel magnification" "Scope marker spans" \
        env SVENVR_PROBE_NATIVE_SCOPE=1 SVENVR_PROBE_SCOPE_MAGNIFICATION=1 "$probe" "$map"
    check "Native eye and scope submission recovery" "Released both eyes|Released the failed scope image" \
        env SVENVR_PROBE_NATIVE_SCOPE=1 SVENVR_PROBE_NATIVE_SUBMIT_RECOVERY=1 "$probe" "$map"
    check "HUD and lens upload recovery" "A busy captured eye|A busy (scope|HUD) upload|Released the failed scope upload" \
        env SVENVR_PROBE_SCOPE_FENCE_DEFERRAL=1 SVENVR_PROBE_HUD_FENCE_DEFERRAL=1 \
        SVENVR_PROBE_SCOPE_UPLOAD_RECOVERY=1 "$probe"
    check "Textured model, hands, flashlight, dynamic light, and effects" \
        "Busy native scope|Submitted both rigid textured hand models|Submitted frames before and after dynamic light expiry|Sven.s flashlight model" \
        env SVENVR_PROBE_NATIVE_SCOPE=1 SVENVR_PROBE_STUDIO=svencoop/models/player/gordon/gordon.mdl \
        SVENVR_PROBE_STUDIO_COLORS="20 170" SVENVR_PROBE_HAND_MODELS=1 SVENVR_PROBE_HELD_FLASHLIGHT=1 \
        SVENVR_PROBE_DYNAMIC_LIGHT="-2480 776 -250 110 255 95 30" SVENVR_PROBE_TEMP_SPRITE=sprites/muzzleflash1.spr \
        SVENVR_PROBE_BEAM=sprites/laserbeam.spr SVENVR_PROBE_PARTICLES=1 SVENVR_PROBE_TRACERS=1 "$probe" "$map"
' -- "$runtime" "$libraries" "$game" || failed=1

for hand in left right; do
    run "Simulated Index $hand-hand wave through the stock Linux relay" --x11 -- bash -ceu '
        export SVENVR_TEST_WAVE_HAND="$1"
        if [[ $1 == left ]]; then export SVENVR_PROBE_POSE_OPT_OUT=1 SVENVR_PROBE_PARTIAL_BINDINGS=1; fi
        SVENVR_PROBE_POSE_WAVE="$PWD/wave.txt" SVENVR_PROBE_CROUCH_TEST=1 \
            SVENVR_PROBE_PROFILE_RETRY=1 bash "$SVENVR_TEST_ROOT/tests/run-monado-controls.sh" "$2" "$3"
        if [[ $1 == left ]]; then
            rg -F "retained 19 of 20 default bindings for /interaction_profiles/valve/index_controller" probe.log
        fi
        game=$4
        libraries=$3
        shift 4
        bash "$SVENVR_TEST_ROOT/tests/run-stock-relay.sh" --full-roster --monado-wave "$PWD/wave.txt" \
            "$@" "$game" ${libraries:+"$libraries"}
    ' -- "$hand" "$runtime" "$libraries" "$game" "${engine_messages[@]}" "${relay_archive[@]}" || failed=1
done
run 'Stock Linux relay restart on the same map and impaired UDP replay' -- \
    bash "$tests/run-stock-relay.sh" --same-map "${relay_archive[@]}" "$game" ${libraries:+"$libraries"} || failed=1
run 'Stock Linux relay transition from svencoop1 to svencoop2' -- \
    bash "$tests/run-stock-relay.sh" --full-roster "${relay_archive[@]}" "$game" ${libraries:+"$libraries"} || failed=1
run 'Stock Linux relay with 32 players' -- \
    bash "$tests/run-stock-relay.sh" --crowd "${engine_messages[@]}" "${relay_archive[@]}" "$game" ${libraries:+"$libraries"} || failed=1
run 'Stock Linux ladder movement' -- \
    bash "$tests/run-stock-relay.sh" --ladder "$game" ${libraries:+"$libraries"} || failed=1
run 'Stock Linux look-directed swimming' -- \
    bash "$tests/run-stock-relay.sh" --swim "$game" ${libraries:+"$libraries"} || failed=1
if (( ${#engine_messages[@]} )); then
    run 'Stock Linux physical grenade launch' -- \
        bash "$tests/run-stock-throw.sh" "$game" "$5" "$6" ${libraries:+"$libraries"} || failed=1
    ladder_archive=()
    if (( ${#client_archive[@]} )); then ladder_archive=(--client-archive "${client_archive[0]}"); fi
    run 'Stock Linux VR ladder steering with independent weapon aim' -- \
        bash "$tests/run-stock-throw.sh" --ladder "${ladder_archive[@]}" "$game" "$5" "$6" ${libraries:+"$libraries"} || failed=1
fi

sign_on=0
run 'Steam-authenticated ordinary LAN sign-on' --x11 -- \
    bash "$tests/run-stock-client.sh" "$game" "$runtime" "$libraries" "$steam_sdk" "${client_archive[@]}" || sign_on=$?
if (( sign_on != 0 && sign_on != 77 )); then failed=1; fi

if (( failed )); then
    printf '\nLinux validation failed. See the failed checks above.\n' >&2
    exit 1
fi
if (( sign_on == 77 )); then
    printf '\nLinux fixtures passed. Steam initialization blocked ordinary LAN sign-on.\n' >&2
    exit 77
fi
printf '\nLinux fixtures and ordinary LAN sign-on passed.\n'
