#!/usr/bin/env bash
# Compare a stock and a VR client against the same unmodified loopback server.
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" || -z ${DISPLAY:-} ||
      -e /dev/dri || -e /dev/nvidiactl || -z ${VK_DRIVER_FILES:-} || $VK_DRIVER_FILES == /dev/null ||
      ( $# != 4 && $# != 5 ) || $1 != /* || ! -x $1/svencoop_linux || ! -x $1/svends_i686 ||
      $2 != /* || ! -r $2 || ( -n $3 && $3 != /* ) || $4 != /* || ! -r $4/steamclient.so ||
      ( $# == 5 && ( $5 != /* || ! -f $5 ) ) ]]; then
    printf 'Use the isolated X11 runner with Lavapipe. Supply the Sven install, Monado manifest, library path, Steam sdk32 directory and optional client archive.\n' >&2
    exit 2
fi
game=$1
monado=$2
libraries=$3
steam_sdk=$4
port=27138
map=svencoop1
for slot in server stock modded; do
    cp -as -- "$game" "$slot"
    rm -rf -- "$slot/svencoop/logs"
    mkdir -p -- "$slot/svencoop/logs"
done
mod_launcher="$SVENVR_TEST_ROOT/scripts/launch-linux.sh"
if (( $# == 5 )); then
    tar -xzf "$5" -C modded -- svenvr
    mod_launcher="$SVENVR_TEST_OUTPUT/modded/svenvr/launch-linux.sh"
    printf 'Staged the archived client for the ordinary-server join test.\n'
fi

server_pid=
client_pid=
cleanup() {
    if [[ -n $client_pid ]]; then kill "$client_pid" 2>/dev/null || true; fi
    if [[ -n $server_pid ]]; then kill "$server_pid" 2>/dev/null || true; fi
    wait 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

mkfifo server.stdin
exec 7<>server.stdin
(
    cd server
    export LD_LIBRARY_PATH="$PWD${libraries:+:$libraries}"
    exec ./svends_i686 -nobreakpad -nomaster -port "$port" -maxplayers 4 +ip 127.0.0.1 \
        +sv_lan 1 +log on +map "$map" <&7
) > server.log 2>&1 &
server_pid=$!

deadline=$((SECONDS + 45))
until rg -qs "Started map \"$map\"" server.log server/svencoop/logs; do
    if ! kill -0 "$server_pid" 2>/dev/null || (( SECONDS >= deadline )); then
        tail -35 server.log >&2
        printf 'Stock server did not start the test map.\n' >&2
        exit 1
    fi
    sleep .2
done
printf 'Stock Sven 5.26 server started %s on loopback port %s.\n' "$map" "$port"
python3 "$SVENVR_TEST_ROOT/tests/check-stock-endpoint.py" "$port"

run_client() {
    local slot=$1 name=$2 deadline result=1
    (
        cd "$slot" || exit 1
        export HOME="$SVENVR_TEST_OUTPUT/$slot-home"
        mkdir -p -- "$HOME/.steam" || exit 1
        ln -s -- "$steam_sdk" "$HOME/.steam/sdk32" || exit 1
        export SteamAppId=225840 SteamGameId=225840 SteamNoOverlay=1 SDL_AUDIODRIVER=dummy
        export LD_LIBRARY_PATH="$PWD${libraries:+:$libraries}"
        command=(./svencoop_linux)
        if [[ $slot == modded ]]; then
            export XR_RUNTIME_JSON="$monado" XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1
            export SVENVR_FOVEATION_LEVEL=0
            command=("$mod_launcher" "$PWD")
        fi
        exec "${command[@]}" -nobreakpad -windowed -w 800 -h 600 -novid -console \
            +name "$name" +connect "127.0.0.1:$port" 7>&-
    ) > "$slot.log" 2>&1 &
    client_pid=$!
    deadline=$((SECONDS + 45))
    while (( SECONDS < deadline )); do
        if rg -qs "$name<.*has entered the game" server.log server/svencoop/logs; then
            if [[ $slot == stock ]] || rg -q 'SvenVR: submitted separate Sven eye passes' "$slot.log"; then
                printf '%s client entered %s and met its render check.\n' "$slot" "$map"
                result=0
                break
            fi
        fi
        if ! kill -0 "$client_pid" 2>/dev/null; then break; fi
        sleep .2
    done
    kill "$client_pid" 2>/dev/null || true
    wait "$client_pid" 2>/dev/null || true
    client_pid=
    if (( result )) && rg -q 'SteamAPI_Init\(\) failed|Steam is running and logged in' "$slot.log" &&
        ! rg -qs "$name<.*has entered the game" server.log server/svencoop/logs; then
        printf '%s client could not initialize Steam before joining.\n' "$slot" >&2
        result=77
    fi
    if (( result )); then tail -20 "$slot.log" >&2; fi
    return "$result"
}

stock_status=0 modded_status=0
run_client stock SvenVRStock || stock_status=$?
run_client modded SvenVRSimulated || modded_status=$?
if (( stock_status == 77 && modded_status == 77 )); then
    printf 'SKIP: Steam initialization failed in both clients before LAN sign-on.\n' >&2
    exit 77
fi
if (( stock_status || modded_status )); then
    printf 'Client join or render check failed (stock %d, modded %d).\n' "$stock_status" "$modded_status" >&2
    exit 1
fi
