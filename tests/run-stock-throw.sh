#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" ||
      -e /dev/dri || -e /dev/nvidiactl || -e /dev/kfd ]]; then
    printf 'Run this test through scripts/run-isolated-test.sh.\n' >&2
    exit 2
fi
windows=false
executable=svends_i686
game_platform=linux
suffix=so
gamedll_key=gamedll_linux
windows_depot=
if [[ ${1:-} == --windows || ${1:-} == --windows-depot ]]; then
    if [[ $1 == --windows-depot ]]; then
        if [[ ${2:-} != /* || ! -r $2/svends.exe ]]; then
            printf 'Pass the absolute path to the Windows binary depot.\n' >&2
            exit 2
        fi
        windows_depot=$2
        shift
    fi
    shift
    windows=true
    executable=svends.exe
    game_platform=win32
    suffix=dll
    gamedll_key=gamedll
    if [[ -z ${DISPLAY:-} ]] || ! command -v wine >/dev/null; then
        printf 'The Windows test requires Wine and the isolated runner’s private X11 display.\n' >&2
        exit 2
    fi
fi
fixture=server_throw
map=svencoop1
result='THROW PROBE'
client_archive=
if [[ ${1:-} == --ladder ]]; then
    shift
    fixture=server_ladder_hook
    map=svencoop2
    result='SvenVR ladder'
    if [[ ${1:-} == --client-archive ]]; then
        if [[ ${2:-} != /* || ! -r $2 || $windows == true ]]; then
            printf 'Pass the absolute path to the Linux client archive.\n' >&2
            exit 2
        fi
        client_archive=$2
        shift 2
    fi
fi
if [[ $# -lt 3 || $# -gt 4 || $1 != /* || $2 != /* || $3 != /* ||
      ! -d $1 || ! -r $2 || ! -r $3/include/meta_api.h ]] ||
    [[ ! -r ${windows_depot:-$1}/$executable ]] ||
    { ! $windows && [[ ! -x $1/$executable ]]; }; then
    printf 'Usage: %s [--windows | --windows-depot /path/to/depot] [--ladder [--client-archive /path/to/client.tar.gz]] /path/to/Sven /path/to/metamod-library /path/to/Metamod-source [library-path]\n' "$0" >&2
    exit 2
fi
stock=$1
metamod=$2
sdk=$3/include

if [[ $fixture == server_ladder_hook && $windows == false ]]; then
    # Sven's stock command delta stores the marker in six bits and the angles in eighths.
    for field in impact_index 'impact_position[0]' 'impact_position[1]' 'impact_position[2]'; do
        if [[ $field == impact_index ]]; then
            encoding='DT_INTEGER, 6, 1.0'
        else
            encoding='DT_SIGNED | DT_FLOAT, 16, 8.0'
        fi
        if ! rg -q -F "DEFINE_DELTA( $field, $encoding )" "$stock/svencoop/delta.lst"; then
            printf 'Stock Sven command delta changed for %s.\n' "$field" >&2
            exit 1
        fi
    done
    client_libraries=${4:-}
    if [[ -n $client_archive ]]; then
        tar -xzf "$client_archive" -- svenvr
        client_libraries="$PWD/svenvr${client_libraries:+:$client_libraries}"
        LD_LIBRARY_PATH="$client_libraries" ldd "$SVENVR_TEST_ROOT/build-linux/desktop_keyboard_test" |
            rg -F "libsvenvr.so => $PWD/svenvr/libsvenvr.so"
    fi
    LD_LIBRARY_PATH="$client_libraries" "$SVENVR_TEST_ROOT/build-linux/desktop_keyboard_test" --ladder-head > ladder-client.log
    sample=$(sed -n 's/^SVENVR_LADDER_COMMAND //p' ladder-client.log)
    if [[ -z $sample ]]; then
        cat ladder-client.log >&2
        exit 1
    fi
    export SVENVR_TEST_LADDER_COMMAND="$sample"
    printf 'Replaying the Linux client ladder command on the stock server.\n'
fi

compiler=(c++ -m32 -fPIC)
if $windows; then
    compiler=(i686-w64-mingw32-g++ -Wl,--kill-at -static)
fi
"${compiler[@]}" -shared -I"$SVENVR_TEST_ROOT/src" -I"$sdk" -I"$sdk/HLSDK/common" \
    -I"$sdk/HLSDK/dlls" -I"$sdk/HLSDK/engine" -I"$sdk/HLSDK/pm_shared" \
    "$SVENVR_TEST_ROOT/tests/$fixture.cpp" -o "fixture.$suffix"
if ! $windows; then
    cat > line-buffer.c <<'EOF'
#include <stdio.h>
__attribute__((constructor)) static void line_buffer_output(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
}
EOF
    cc -m32 -fPIC -shared line-buffer.c -o line-buffer.so
fi

cp -as -- "$stock" game
if [[ -n $windows_depot ]]; then
    cp -as --remove-destination -- "$windows_depot/." game/
fi
cd game
mkdir -p svencoop/logs svencoop/scripts/plugins/SvenVR svencoop/addons/metamod/dlls
sed "s@^$gamedll_key .*@$gamedll_key \"addons/metamod/dlls/metamod.$suffix\"@" \
    svencoop/liblist.gam > ../fixture.liblist
rm -f svencoop/liblist.gam svencoop/addons/metamod/{plugins,config}.ini \
    svencoop/addons/metamod/dlls/{metamod,fixture}."$suffix" \
    svencoop/default_plugins.txt svencoop/scripts/plugins/SvenVR/poses.as
mv ../fixture.liblist svencoop/liblist.gam
cp "$metamod" "svencoop/addons/metamod/dlls/metamod.$suffix"
cp "../fixture.$suffix" "svencoop/addons/metamod/dlls/fixture.$suffix"
printf '%s addons/metamod/dlls/fixture.%s\n' "$game_platform" "$suffix" > svencoop/addons/metamod/plugins.ini
printf 'gamedll dlls/server.%s\n' "$suffix" > svencoop/addons/metamod/config.ini
cp "$SVENVR_TEST_ROOT/server/svenvr_plugins.txt" svencoop/default_plugins.txt
if [[ $fixture == server_ladder_hook ]]; then
    sed 's/const bool SvenVRTestSeparateLadder = false;/const bool SvenVRTestSeparateLadder = true;/' \
        "$SVENVR_TEST_ROOT/tests/server_ladder.as" > svencoop/scripts/plugins/SvenVR/poses.as
else
    cp "$SVENVR_TEST_ROOT/tests/server_throw.as" svencoop/scripts/plugins/SvenVR/poses.as
fi
find svencoop/logs -type l -delete
find . -maxdepth 2 -type l -name 'console*.log' -delete

server_args=(-nobreakpad -nomaster -port 27137 -maxplayers 4 +sv_lan 1 +developer 1 +map "$map")
if $windows; then
    export WINEPREFIX="$SVENVR_TEST_OUTPUT/wine" WINEDEBUG=-all
    log="console-$(date +%F).log"
    wine ./svends.exe -console -condebug "${server_args[@]}" > ../wine.log 2>&1 &
else
    export LD_LIBRARY_PATH="$PWD${4:+:$4}"
    log=../server.log
    mkfifo ../console
    exec 7<>../console
    LD_PRELOAD=../line-buffer.so ./svends_i686 "${server_args[@]}" <&7 > "$log" 2>&1 &
fi
server=$!
cleanup() {
    kill "$server" 2>/dev/null || true
    wait "$server" 2>/dev/null || true
    if $windows; then wineserver -k 2>/dev/null || true; fi
}
trap cleanup EXIT
for ((attempt = 0; attempt < 450; ++attempt)); do
    if [[ -r $log ]] && rg -q "$result (PASS|FAIL)|compilation failed|Not allowed:" "$log"; then break; fi
    kill -0 "$server" 2>/dev/null || break
    sleep .2
done
if [[ ! -r $log ]] || ! rg "$result PASS" "$log" ||
    { [[ $fixture == server_ladder_hook ]] && ! rg -q 'SvenVR ladder hook PASS' "$log"; }; then
    if [[ -r $log ]]; then tail -n 65 "$log" >&2; fi
    if $windows; then tail -n 20 ../wine.log >&2; fi
    exit 1
fi
if [[ $fixture == server_ladder_hook ]]; then
    rg 'SvenVR ladder (displacement|hook PASS)' "$log"
else
    rg 'THROW FIXTURE: phase' "$log"
fi
