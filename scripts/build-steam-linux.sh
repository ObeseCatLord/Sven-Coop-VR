#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 || ! -f $1/CMakeLists.txt || ! -f $1/include/openxr/openxr.h ]]; then
    printf 'Usage: %s /path/to/OpenXR-SDK /path/to/build-output\n' "$0" >&2
    exit 2
fi
project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
openxr=$(realpath -e -- "$1")
mkdir -p -- "$2"
out=$(mktemp -d -- "$(realpath -e -- "$2")/sniper.XXXXXXXX")
sdk_image=${SVENVR_STEAM_SDK_IMAGE:-registry.gitlab.steamos.cloud/steamrt/sniper/sdk@sha256:bb30053d3cd19d35c76ae69b2790dbaa1430448006f8240cb6d7e723f2d1940e}
downloaded_image=0
keep_payload=0
cleanup() {
    local status=$?
    if (( keep_payload )); then
        rm -rf -- "$out/openxr" "$out/build" "$out/loader" "$out/pose-server" || status=1
    else
        rm -rf -- "$out" || status=1
    fi
    if (( downloaded_image )) && docker image inspect "$sdk_image" >/dev/null 2>&1; then
        docker image rm "$sdk_image" >/dev/null || printf 'Could not remove the temporary SDK image: %s\n' "$sdk_image" >&2
    fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

mounts=(
    --mount "type=bind,src=$project,dst=/svenvr,readonly"
    --mount "type=bind,src=$openxr,dst=/openxr,readonly"
    --mount "type=bind,src=$out,dst=/out"
)
if [[ -n ${SVENVR_OPENVR_SDK:-} ]]; then
    openvr=$(realpath -e -- "$SVENVR_OPENVR_SDK")
    if [[ ! -r $openvr/headers/openvr_capi.h || ! -r $openvr/LICENSE ]]; then
        printf 'SVENVR_OPENVR_SDK must point to an OpenVR SDK checkout.\n' >&2
        exit 2
    fi
    mounts+=(--mount "type=bind,src=$openvr,dst=/openvr,readonly")
fi

# Serialize SDK ownership within this checkout so one build cannot remove another's image.
mkdir -p -- "$project/.lab"
exec {sdk_lock}>"$project/.lab/steam-sdk.lock"
flock "$sdk_lock"
if ! docker image inspect "$sdk_image" >/dev/null 2>&1; then
    if [[ ${SVENVR_KEEP_STEAM_SDK:-0} != 1 ]]; then
        downloaded_image=1
    fi
    docker pull "$sdk_image"
fi

docker run --pull never --rm --network none --cap-drop ALL --security-opt no-new-privileges \
    --user "$(id -u):$(id -g)" --env HOME=/tmp \
    --env PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig \
    "${mounts[@]}" "$sdk_image" bash -ceu '
    openvr=()
    if [[ -f /openvr/headers/openvr_capi.h ]]; then
        openvr=(-DSVENVR_OPENVR_HEADERS=/openvr/headers)
    fi
    cmake -S /openxr -B /out/openxr -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 \
        -DCMAKE_INSTALL_PREFIX=/out/loader -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF
    cmake --build /out/openxr --parallel 4
    cmake --install /out/openxr
    cmake -S /svenvr -B /out/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-m32 \
        -DOpenXR_DIR=/out/loader/lib/cmake/openxr -DBUILD_TESTING=OFF -DSVENVR_REQUIRE_VULKAN_WORLD=ON \
        "${openvr[@]}"
    cmake --build /out/build --parallel 4
    cmake --install /out/build --component linux-steam --prefix /out/payload
    cmake --install /out/build --component pose-server --prefix /out/pose-server

    payload=/out/payload/svenvr
    install -m 644 /out/loader/lib/libopenxr_loader.so.1 "$payload/"
    install -m 644 /openxr/LICENSE "$payload/OpenXR-SDK-LICENSE"
    install -m 644 /openxr/src/external/jsoncpp/LICENSE "$payload/JsonCpp-LICENSE"
    libraries=("$payload/libsvenvr.so" "$payload/svenvr_xr_info" "$payload/libopenxr_loader.so.1")
    if (( ${#openvr[@]} )); then
        install -m 644 /openvr/LICENSE "$payload/OpenVR-LICENSE"
        if [[ -r /openvr/bin/linux32/libopenvr_api.so ]]; then
            install -m 644 /openvr/bin/linux32/libopenvr_api.so "$payload/"
            libraries+=("$payload/libopenvr_api.so")
        fi
    fi

    for file in "${libraries[@]}"; do
        readelf -h "$file" | grep -Eq "Machine:.*Intel 80386"
        dependencies=$(LD_LIBRARY_PATH="$payload" ldd "$file")
        if [[ $dependencies == *"not found"* ]]; then
            printf "%s\n" "$dependencies" >&2
            exit 1
        fi
        printf "%s requires up to " "${file##*/}"
        readelf --version-info "$file" | grep -oE "GLIBC_[0-9.]+" | sort -Vu | tail -1
    done

    tar -czf /out/svenvr-linux-i386.tar.gz -C /out/payload svenvr
    tar -czf /out/svenvr-pose-server.tar.gz -C /out/pose-server README.md svenvr_plugins.txt svencoop
    cd /out
    sha256sum svenvr-linux-i386.tar.gz svenvr-pose-server.tar.gz > SHA256SUMS
'
keep_payload=1
printf 'Steam payload: %s/payload/svenvr\n' "$out"
printf 'Client and pose-server archives with checksums: %s\n' "$out"
