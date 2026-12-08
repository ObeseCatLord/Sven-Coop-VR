#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" ||
      -e /dev/dri || -e /dev/nvidiactl || -e /dev/kfd || $# -lt 1 || $# -gt 2 || ! -r $1 ]]; then
    printf 'Run through scripts/run-isolated-test.sh with the 32-bit Monado manifest and optional 32-bit library path.\n' >&2
    exit 2
fi
export XR_RUNTIME_JSON="$1" LD_LIBRARY_PATH="${2:-}"
export XRT_COMPOSITOR_NULL=1 P_OVERRIDE_ACTIVE_CONFIG=simulated SIMULATED_ENABLE=1
probe="$SVENVR_TEST_ROOT/build-linux/svenvr_xr_info"
cc -m32 -Wall -Wextra -fPIC -shared "$SVENVR_TEST_ROOT/tests/preflight_frame_loss.c" -ldl -o preflight-loss.so

for function in xrBeginFrame xrLocateViews; do
    status=0
    SVENVR_TEST_PREFLIGHT_LOSS="$function" LD_PRELOAD=./preflight-loss.so \
        "$probe" --submit-vulkan-frame > "$function.log" 2>&1 || status=$?
    if [[ $status -ne 1 ]] ||
        ! rg "Probe $function stopped" "$function.log" ||
        ! rg "Closed the frame empty before destroying the session" "$function.log"; then
        tail -n 30 "$function.log" >&2
        exit 1
    fi
done
