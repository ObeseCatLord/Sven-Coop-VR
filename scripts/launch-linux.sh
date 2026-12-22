#!/usr/bin/env bash
set -euo pipefail
usage() {
    printf 'Usage: %s [--steam-frame | --check-frame | --check-frame-controllers | --check-frame-eye-tracking | --check-vulkan] /path/to/isolated/sven-copy [game arguments]\n' "$0" >&2
}

mode=${1:-}
case "$mode" in
    --steam-frame|--check-frame|--check-frame-controllers|--check-frame-eye-tracking|--check-vulkan) shift ;;
    -h|--help) usage; exit 0 ;;
    --) mode=; shift ;;
    -*) usage; exit 2 ;;
    *) mode= ;;
esac
if (( $# < 1 )) || [[ $mode == --check-* && $# != 1 ]]; then
    usage
    exit 2
fi
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
game=$(realpath -- "$1")
project=$(dirname -- "$script_dir")
binaries="$project/build-linux"
if [[ $script_dir == "$game/svenvr" ]]; then
    binaries="$script_dir"
fi
mod=${SVENVR_LIBRARY:-$binaries/libsvenvr.so}
shift
# Sven's launcher sets this bit itself, but skips that step when GAMEEXE is set.
if [[ -f $game/svencoop_linux && ! -x $game/svencoop_linux ]]; then
    chmod +x -- "$game/svencoop_linux" || true
fi
if [[ ! -r $mod || ! -x $game/svencoop_linux ]]; then
    printf 'Expected a built i386 adapter and svencoop_linux in the game copy.\n' >&2
    exit 1
fi
verify_game_library() {
    local library=$1 expected=$2 hash
    if ! hash=$(sha256sum < "$game/$library") || [[ ${hash%% *} != "$expected" ]]; then
        printf '%s does not match the verified Sven Co-op 5.26 build.\n' "$library" >&2
        exit 1
    fi
}
verify_game_library svencoop/cl_dlls/client.so 50580344e1c59b3c77e8e4e52ed9f185fcec7da2da936873ec122f12c735a022
verify_game_library hw.so 8cead76a51204a4ba1036c85cc2099b7c3542950d924846a9aa2ccf619df7dfd
cd "$game"
export SteamAppId=225840
if [[ $binaries == "$script_dir" ]]; then
    export LD_LIBRARY_PATH="$script_dir:$game${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
else
    export LD_LIBRARY_PATH="$game${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
if [[ $mode == --check-* ]]; then
    probe="$binaries/svenvr_xr_info"
    if [[ ! -x $probe ]]; then
        printf 'Expected the built i386 OpenXR probe at %s.\n' "$probe" >&2
        exit 1
    fi
    if [[ $mode == --check-vulkan ]]; then
        exec "$probe" --submit-vulkan-frame
    fi
    if [[ $mode == --check-frame-controllers ]]; then
        exec "$probe" --require-frame --check-controllers
    fi
    if [[ $mode == --check-frame-eye-tracking ]]; then
        exec "$probe" --require-frame --check-eye-tracking
    fi
    exec "$probe" --require-frame
fi
export SVENVR_OPENXR="${SVENVR_OPENXR:-1}"
export SVENVR_STEREO="${SVENVR_STEREO:-1}"
if [[ $mode == --steam-frame ]]; then
    export SVENVR_GRAPHICS="${SVENVR_GRAPHICS:-prefer-vulkan}"
    export SVENVR_VULKAN_WORLD="${SVENVR_VULKAN_WORLD:-1}"
fi
if [[ ${SVENVR_AUDIO:-} == pipewire ]]; then
    # ALSA treats spaces in its config path as separators.
    exec {alsa_fd}<"$script_dir/alsa-pipewire.conf"
    export ALSA_CONFIG_PATH="/proc/self/fd/$alsa_fd"
    export SDL_AUDIODRIVER=alsa
fi
# The ELF loader splits LD_PRELOAD on spaces. The installed adapter is
# first on LD_LIBRARY_PATH. A local development override can use an fd.
if [[ $script_dir == "$game/svenvr" && $mod == "$script_dir/libsvenvr.so" ]]; then
    preload=libsvenvr.so
else
    exec {module_fd}<"$mod"
    preload="/proc/self/fd/$module_fd"
fi
export LD_PRELOAD="$preload${LD_PRELOAD:+:$LD_PRELOAD}"
exec ./svencoop_linux "$@"
