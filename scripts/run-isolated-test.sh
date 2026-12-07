#!/usr/bin/env bash
# Run a local test with no access to host graphics devices or desktop sockets.
set -euo pipefail

if [[ $# -lt 1 ]]; then
    printf 'Usage: %s [--x11] -- command [arguments...]\n' "$0" >&2
    exit 2
fi

x11=0
if [[ $1 == --x11 ]]; then
    x11=1
    shift
fi
if [[ ${1:-} != -- || $# -lt 2 ]]; then
    printf 'Pass the test command after --.\n' >&2
    exit 2
fi
shift

for cmd in bwrap timeout; do
    if ! command -v "$cmd" >/dev/null; then
        printf '%s is required to run the isolated test.\n' "$cmd" >&2
        exit 1
    fi
done
if (( x11 )) && { ! command -v xvfb-run >/dev/null || ! command -v xauth >/dev/null; }; then
    printf 'Private X11 tests require xvfb-run and xauth.\n' >&2
    exit 1
fi
mesa_egl=/usr/share/glvnd/egl_vendor.d/50_mesa.json
if [[ ! -r $mesa_egl ]]; then
    if (( x11 )); then
        printf 'Private X11 tests require the Mesa EGL vendor manifest.\n' >&2
        exit 1
    fi
    mesa_egl=/dev/null
fi

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
mkdir -p -- "$project/.lab"
scratch=$(mktemp -d -- "$project/.lab/isolated.XXXXXXXX")
mkdir -m 700 -- "$scratch/home" "$scratch/runtime"
icd=/dev/null
if [[ -n ${SVENVR_LAVAPIPE_ICD:-} ]]; then
    icd=$(realpath -e -- "$SVENVR_LAVAPIPE_ICD")
    if [[ ! -f $icd ]]; then
        printf 'The Lavapipe ICD must be a regular manifest file.\n' >&2
        exit 1
    fi
fi

printf 'Isolated test output directory: %s\n' "$scratch"
exec timeout --kill-after=5s 240s bwrap \
    --die-with-parent --new-session --unshare-pid --unshare-net --unshare-ipc --unshare-uts \
    --ro-bind / / --dev /dev --proc /proc --tmpfs /sys --tmpfs /run --perms 1777 --tmpfs /tmp \
    --bind "$scratch" "$scratch" --chdir "$scratch" --clearenv \
    --setenv PATH /usr/bin:/bin --setenv LANG C.UTF-8 \
    --setenv HOME "$scratch/home" --setenv XDG_RUNTIME_DIR "$scratch/runtime" \
    --setenv SVENVR_TEST_ROOT "$project" --setenv SVENVR_TEST_OUTPUT "$scratch" \
    --setenv LIBGL_ALWAYS_SOFTWARE 1 --setenv GALLIUM_DRIVER llvmpipe \
    --setenv __GLX_VENDOR_LIBRARY_NAME mesa --setenv __EGL_VENDOR_LIBRARY_FILENAMES "$mesa_egl" \
    --setenv VK_LOADER_LAYERS_DISABLE '~implicit~' \
    --setenv VK_DRIVER_FILES "$icd" --setenv VK_ICD_FILENAMES "$icd" \
    -- /bin/bash -ceu '
        ulimit -c 0
        if [[ -e /dev/dri || -e /dev/kfd || -e /dev/nvidiactl || -e /tmp/.X11-unix ||
              -n ${DISPLAY:-} || -n ${WAYLAND_DISPLAY:-} ]]; then
            printf "The GPU or host display is visible inside the test sandbox.\n" >&2
            exit 1
        fi
        for fd in /proc/$$/fd/*; do
            case "$(readlink "$fd" || true)" in
                /dev/dri/*|/dev/nvidia*|/dev/kfd)
                    printf "The test inherited a GPU device descriptor.\n" >&2
                    exit 1 ;;
            esac
        done
        x11=$1
        shift
        if (( x11 )); then
            mkdir -m 1777 /tmp/.X11-unix
            exec xvfb-run -a -e "$SVENVR_TEST_OUTPUT/xvfb.log" \
                -s "-screen 0 1280x800x24 -nolisten tcp -extension DRI3" -- "$@"
        fi
        exec "$@"
    ' -- "$x11" "$@"
