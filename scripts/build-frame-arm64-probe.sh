#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 || ! -f $1/include/openxr/openxr.h ]]; then
    printf 'Usage: %s /path/to/OpenXR-SDK /path/to/output [ARM64 CMake toolchain file]\n' "$0" >&2
    exit 2
fi

project=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
openxr=$(realpath -e -- "$1")
mkdir -p -- "$2"
out=$(mktemp -d -- "$(realpath -e -- "$2")/frame-arm64.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
toolchain=()
if [[ $# == 3 ]]; then
    toolchain=(-DCMAKE_TOOLCHAIN_FILE="$(realpath -e -- "$3")")
fi
elf_reader=$(command -v readelf || command -v aarch64-linux-gnu-readelf)

cmake -S "$openxr" -B "$out/openxr" -G Ninja "${toolchain[@]}" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DCMAKE_INSTALL_PREFIX="$out/loader" -DCMAKE_INSTALL_LIBDIR=lib
cmake --build "$out/openxr" --parallel 4
cmake --install "$out/openxr"

cmake -S "$project" -B "$out/build" -G Ninja "${toolchain[@]}" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DSVENVR_BUILD_DESKTOP=OFF \
    -DSVENVR_REQUIRE_VULKAN_WORLD=ON -DOpenXR_DIR="$out/loader/lib/cmake/openxr" \
    '-DCMAKE_INSTALL_RPATH=$ORIGIN'
cmake --build "$out/build" --parallel 4 --target svenvr_xr_info

for file in "$out/build/svenvr_xr_info" "$out/loader/lib/libopenxr_loader.so.1"; do
    elf_header=$(LC_ALL=C "$elf_reader" -h "$file")
    if [[ $elf_header != *AArch64* ]]; then
        printf '%s is not an ARM64 ELF binary. Use an ARM64 host or cross toolchain.\n' "$file" >&2
        exit 1
    fi
done

payload="$out/payload/svenvr-frame-probe-arm64"
cmake --install "$out/build" --component frame-probe --prefix "$payload"
install -m 644 "$out/loader/lib/libopenxr_loader.so.1" "$payload/"
install -m 644 "$openxr/LICENSE" "$payload/OpenXR-SDK-LICENSE"
install -m 644 "$openxr/src/external/jsoncpp/LICENSE" "$payload/JsonCpp-LICENSE"
rm -rf -- "$out/openxr" "$out/build" "$out/loader"
trap - EXIT
printf 'Steam Frame ARM64 probe: %s\n' "$payload"
