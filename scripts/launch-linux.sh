#!/usr/bin/env bash
set -euo pipefail
usage() {
    printf 'Usage: %s [--steam-frame | --check-frame | --check-frame-controllers] /path/to/isolated/sven-copy [game arguments]\n' "$0" >&2
}

mode=${1:-}
case "$mode" in
    --steam-frame|--check-frame|--check-frame-controllers) shift ;;
    -h|--help) usage; exit 0 ;;
    --) mode=; shift ;;
    -*) usage; exit 2 ;;
    *) mode= ;;
esac
if (( $# < 1 )) || [[ $mode == --check-frame* && $# != 1 ]]; then
    usage
    exit 2
fi
project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
mod=${SVENVR_LIBRARY:-$project/build-linux/libsvenvr.so}
game=$(realpath -- "$1")
shift
if [[ ! -r $mod || ! -x $game/svencoop_linux ]]; then
    printf 'Expected a built i386 adapter and svencoop_linux in the game copy.\n' >&2
    exit 1
fi
client_hash=$(sha256sum "$game/svencoop/cl_dlls/client.so")
engine_hash=$(sha256sum "$game/hw.so")
if [[ ${client_hash%% *} != 50580344e1c59b3c77e8e4e52ed9f185fcec7da2da936873ec122f12c735a022 ||
      ${engine_hash%% *} != 8cead76a51204a4ba1036c85cc2099b7c3542950d924846a9aa2ccf619df7dfd ]]; then
    printf 'The Linux client or renderer does not match the verified Sven Co-op 5.26 build.\n' >&2
    exit 1
fi
cd "$game"
export SteamAppId=225840
export LD_LIBRARY_PATH="$game${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [[ $mode == --check-frame* ]]; then
    probe="$project/build-linux/svenvr_xr_info"
    if [[ ! -x $probe ]]; then
        printf 'Build the i386 svenvr_xr_info target in build-linux first.\n' >&2
        exit 1
    fi
    if [[ $mode == --check-frame-controllers ]]; then
        exec "$probe" --require-frame --check-controllers
    fi
    exec "$probe" --require-frame
fi
if [[ $mode == --steam-frame ]]; then
    export SVENVR_OPENXR="${SVENVR_OPENXR:-1}"
    export SVENVR_STEREO="${SVENVR_STEREO:-1}"
    export SVENVR_GRAPHICS="${SVENVR_GRAPHICS:-vulkan}"
    export SVENVR_VULKAN_WORLD="${SVENVR_VULKAN_WORLD:-1}"
fi
if [[ ${SVENVR_AUDIO:-} == pipewire ]]; then
    # ALSA treats spaces in its config path as separators.
    exec {alsa_fd}<"$project/scripts/alsa-pipewire.conf"
    export ALSA_CONFIG_PATH="/proc/self/fd/$alsa_fd"
    export SDL_AUDIODRIVER=alsa
fi
# The ELF loader splits LD_PRELOAD on spaces. A retained descriptor also
# supports the default project folder name without a temporary symlink.
exec {module_fd}<"$mod"
export LD_PRELOAD="/proc/self/fd/$module_fd${LD_PRELOAD:+:$LD_PRELOAD}"
exec ./svencoop_linux "$@"
