#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" || -z ${DISPLAY:-} ||
      -e /dev/dri || -e /dev/nvidiactl || $# -lt 1 || $# -gt 2 || ! -r $1 ]]; then
    printf 'Run through scripts/run-isolated-test.sh --x11 with a Monado runtime manifest and optional 32-bit library path.\n' >&2
    exit 2
fi
export XR_RUNTIME_JSON="$1" LD_LIBRARY_PATH="${2:-}"
export P_OVERRIDE_ACTIVE_CONFIG=remote XRT_COMPOSITOR_NULL=1 SVENVR_PROBE_REMOTE_INPUT=1
export SVENVR_PROBE_ONE_HAND_TEST=1

wave_hand=${SVENVR_TEST_WAVE_HAND:-right}
case "$wave_hand" in
    right|left) ;;
    *) printf 'SVENVR_TEST_WAVE_HAND must be left or right.\n' >&2; exit 2 ;;
esac

mkfifo input
exec 7<>input
"$SVENVR_TEST_ROOT/build-linux/vulkan_gl_probe" > probe.log 2>&1 &
probe=$!
python3 "$SVENVR_TEST_ROOT/tests/monado-remote-input.py" <&7 > sender.log 2>&1 &
sender=$!
cleanup() {
    kill "$probe" "$sender" 2>/dev/null || true
    wait "$probe" "$sender" 2>/dev/null || true
}
trap cleanup EXIT
wait_for_input() {
    local message=$1 i
    for ((i=0; i<125; ++i)); do
        if rg -q "$message" probe.log; then return 0; fi
        kill -0 "$probe" "$sender" 2>/dev/null || break
        sleep .05
    done
    return 1
}

check_crouch() {
    if [[ -z ${SVENVR_PROBE_CROUCH_TEST:-} ]]; then return 0; fi
    printf '%s\n' '{"head":{"pose":[0,0,0,1,0,1.35,0]}}' >&7 &&
        wait_for_input 'met the configured crouch threshold' &&
        printf '%s\n' '{"head":{"pose":[0,0,0,1,0,1.45,0]}}' >&7 &&
        wait_for_input 'crouch stayed active during a partial rise' &&
        printf '%s\n' '{"head":{"pose":[0,0,0,1,0,1.6,0]}}' >&7 &&
        wait_for_input 'crouch released at the calibrated height'
}

raise_wave_hand() {
    local left_height=1.3 right_height=1.3
    if [[ $wave_hand == left ]]; then left_height=1.65; else right_height=1.65; fi
    printf '{"head":{"pose":[0.173648,0,0,0.984808,0,1.6,0]},"left":{"thumbstick":[0,0.8],"pose":[0,0,0,1,-0.2,%s,-0.5]},"right":{"thumbstick":[0.8,0],"trigger_value":1,"squeeze_value":1,"a_click":true,"linear_velocity":[-1,0.5,-2],"pose":[0,0,0,1,0.2,%s,-0.5]}}\n' \
        "$left_height" "$right_height" >&7
}

lower_wave_hand() {
    if [[ $wave_hand == left ]]; then
        printf '%s\n' '{"head":{"pose":[0,0,0,1,0,1.6,0]},"left":{"pose":[0,0,0,1,-0.2,1.3,-0.5]},"right":{"thumbstick":[0.8,0]}}' >&7
    else
        printf '%s\n' '{"head":{"pose":[0,0,0,1,0,1.6,0]},"right":{"thumbstick":[0.8,0],"pose":[0,0,0,1,0.2,1.3,-0.5]}}' >&7
    fi
}

move_past_reach_limit() {
    if [[ -z ${SVENVR_PROBE_POSE_WAVE:-} ]]; then return 0; fi
    # 68.49, -50.49, 0 in game units. It lies outside the radius of 85
    # but rounds to a point within it.
    printf '%s\n' '{"right":{"pose":[0,0,0,1,1.26225,0.95,-1.71225]}}' >&7 &&
        wait_for_input 'located the tracked right hand just beyond the relay reach limit'
}

restore_right_tracking() {
    local height=1.65
    if [[ $wave_hand == left ]]; then height=1.3; fi
    printf '{"right":{"active":true,"pose":[0,0,0,1,0.2,%s,-0.5]}}\n' "$height" >&7
}

if ! { wait_for_input 'initial controls released' && check_crouch &&
    printf '%s\n' '{"right":{"a_click":true}}' >&7 &&
    wait_for_input 'one-hand crouch stayed off on press' &&
    printf '%s\n' '{"right":{"a_click":false}}' >&7 &&
    wait_for_input 'one-hand crouch toggled on release' &&
    raise_wave_hand &&
    wait_for_input 'detected a raised hand' &&
    move_past_reach_limit &&
    printf '%s\n' '{"right":{"active":false}}' >&7 &&
    wait_for_input 'detected inactive right hand' &&
    restore_right_tracking &&
    wait_for_input 'recovered tracking with held inputs still blocked' &&
    printf '%s\n' '{"left":{"thumbstick":[0,0]},"right":{"thumbstick":[0,0],"trigger_value":0,"squeeze_value":0,"a_click":false}}' >&7 &&
    wait_for_input 'detected trigger, grip and stick release' &&
    lower_wave_hand &&
    wait "$probe" && rg -q 'recovered stick movement after centering' probe.log; }; then
    tail -n 35 probe.log sender.log >&2
    exit 1
fi
rg 'OpenXR remote input:|Submitted [0-9]' probe.log
