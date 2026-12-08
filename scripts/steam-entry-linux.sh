#!/usr/bin/env bash
# Sven's Linux launcher invokes GAMEEXE inside the normal Steam runtime.
set -euo pipefail
payload=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
game=$(dirname -- "$payload")

case "${SVENVR_FRAME_MODE:-play}" in
    play) exec "$payload/launch-linux.sh" --steam-frame "$game" "$@" ;;
    preflight) check=--check-frame ;;
    controllers) check=--check-frame-controllers ;;
    eye-tracking) check=--check-frame-eye-tracking ;;
    vulkan) check=--check-vulkan ;;
    *)
        printf 'SVENVR_FRAME_MODE accepts play, preflight, controllers, eye-tracking, or vulkan.\n' >&2
        exit 2
        ;;
esac

# Report capability failures without making Sven's stock launcher open its crash dialog.
status=0
"$payload/launch-linux.sh" "$check" "$game" 2>&1 | tee "$payload/frame-check.log" || status=$?
printf 'SvenVR preflight exit status: %d\n' "$status" | tee -a "$payload/frame-check.log"
