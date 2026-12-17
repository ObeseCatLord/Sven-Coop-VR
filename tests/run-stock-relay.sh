#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" || -e /dev/dri || -e /dev/nvidiactl ]]; then
    printf 'Run this test through scripts/run-isolated-test.sh.\n' >&2
    exit 2
fi
windows=false
full_roster=false
crowd=false
same_map=false
executable=svends_i686
windows_depot=
wine_observer=
monado_wave=
metamod=
metamod_sdk=
pose_archive=
client_archive=
movement_test=
usage() {
    printf 'Usage: %s [--windows | --windows-depot /absolute/path/to/depot] [--wine-observer /absolute/path/to/avatar_subscription_test.exe] [--same-map] [--full-roster] [--crowd | --monado-wave /absolute/path/to/capture | --ladder | --swim] [--pose-server-archive /absolute/path/to/svenvr-pose-server.tar.gz] [--client-archive /absolute/path/to/svenvr-linux-i386.tar.gz] [--engine-messages /path/to/metamod.so /path/to/Metamod-source] /absolute/path/to/sven [absolute/library/directories]\n' "$0" >&2
    exit 2
}
while (( $# )); do
    case $1 in
        --windows)
            windows=true
            executable=svends.exe
            ;;
        --windows-depot)
            (( $# >= 2 )) || usage
            [[ $2 == /* && -x $2/svends.exe ]] || usage
            windows=true
            executable=svends.exe
            windows_depot=$2
            shift
            ;;
        --wine-observer)
            (( $# >= 2 )) || usage
            [[ $2 == /* && -f $2 ]] || usage
            wine_observer=$2
            shift
            ;;
        --monado-wave)
            (( $# >= 2 )) || usage
            [[ $2 == /* && -f $2 ]] || usage
            monado_wave=$2
            shift
            ;;
        --engine-messages)
            (( $# >= 3 )) || usage
            [[ $2 == /* && -r $2 && $3 == /* && -r $3/include/meta_api.h ]] || usage
            metamod=$2
            metamod_sdk=$3/include
            shift 2
            ;;
        --pose-server-archive)
            (( $# >= 2 )) || usage
            [[ $2 == /* && -f $2 ]] || usage
            pose_archive=$2
            shift
            ;;
        --client-archive)
            (( $# >= 2 )) || usage
            [[ $2 == /* && -f $2 ]] || usage
            client_archive=$2
            shift
            ;;
        --same-map) same_map=true ;;
        --full-roster) full_roster=true ;;
        --crowd) crowd=true ;;
        --ladder|--swim)
            [[ -z $movement_test ]] || usage
            movement_test=${1#--}
            ;;
        *) break ;;
    esac
    shift
done
use_wine=false
if $windows || [[ -n $wine_observer ]]; then
    use_wine=true
    if [[ -z ${DISPLAY:-} ]] || ! command -v wine >/dev/null; then
        printf 'The Windows server or observer requires Wine and the runner’s private X11 display.\n' >&2
        exit 2
    fi
    export WINEPREFIX="$SVENVR_TEST_OUTPUT/wine" WINEDEBUG=-all
fi
if [[ $# -lt 1 || $# -gt 2 || $1 != /* || ! -d $1 ]] ||
   [[ -z $windows_depot && ! -x $1/$executable ]] || { $crowd && $full_roster; } ||
   { [[ -n $monado_wave ]] && $crowd; } ||
   { $same_map && { $crowd || [[ -n $monado_wave ]]; }; } ||
   { [[ -n $client_archive && -n $wine_observer ]]; } ||
   { [[ -n $movement_test ]] && { $crowd || $full_roster || $same_map || [[ -n $monado_wave || -n $wine_observer || -n $pose_archive || -n $client_archive ]]; }; } ||
   { [[ $movement_test == swim ]] && $use_wine; } ||
   { [[ -n $metamod ]] && { $use_wine || { [[ -z $monado_wave ]] && ! $crowd; }; }; }; then
    usage
fi
if [[ $# == 2 ]]; then
    IFS=: read -r -a library_dirs <<< "$2"
    if [[ $2 == *: || $2 == *$'\n'* ]] || (( ! ${#library_dirs[@]} )); then
        printf 'The library path must contain existing absolute directories separated by colons.\n' >&2
        exit 2
    fi
    for directory in "${library_dirs[@]}"; do
        if [[ $directory != /* || ! -d $directory ]]; then
            printf 'Invalid library directory: %s\n' "$directory" >&2
            exit 2
        fi
    done
fi

observer=("$SVENVR_TEST_ROOT/build-linux/avatar_subscription_test")
if [[ -n $wine_observer ]]; then
    observer=(wine "$wine_observer")
elif [[ -n $client_archive ]]; then
    adapter_test="$SVENVR_TEST_ROOT/build-linux/avatar_adapter_test"
    if [[ ! -x $adapter_test ]]; then
        printf 'Build the Linux avatar_adapter_test target with the native renderer before replaying a client archive.\n' >&2
        exit 2
    fi
    mkdir -- observer-payload
    tar -xzf "$client_archive" -C observer-payload -- svenvr
    payload="$PWD/observer-payload/svenvr"
    observer_libraries="$payload:$PWD/game${2:+:$2}"
    observer=(env "LD_LIBRARY_PATH=$observer_libraries" "$adapter_test")
elif [[ -z $movement_test && ! -x ${observer[0]} ]]; then
    printf 'Build the Linux avatar_subscription_test target before running the relay fixture.\n' >&2
    exit 2
fi

replay_roster() {
    local player directory name filename weapon player_count=0 weapon_count=0 head_count=0
    for player in svencoop/models/player/*/*.mdl; do
        directory=${player%/*}
        name=${directory##*/}.mdl
        filename=${player##*/}
        [[ ${filename,,} == "${name,,}" ]] || continue
        if ! "$@" "$player" svencoop/models/p_crowbar.mdl > ../roster.log 2>&1; then
            printf 'Player rig failed: %s\n' "$player" >&2
            cat ../roster.log >&2
            return 1
        fi
        ((++player_count))
    done
    for weapon in svencoop/models/p_*.mdl; do
        if ! "$@" svencoop/models/player/gordon/gordon.mdl "$weapon" > ../roster.log 2>&1; then
            printf 'Held rig failed: %s\n' "$weapon" >&2
            cat ../roster.log >&2
            return 1
        fi
        if [[ $weapon == */p_headcrab_* ]]; then
            ((++head_count))
        else
            ((++weapon_count))
        fi
    done
    (( player_count && weapon_count )) || return 1
    printf 'Full roster: %d player rigs, %d arm-attached models, and %d head-attached models preserved their joint lengths.\n' \
        "$player_count" "$weapon_count" "$head_count"
}

if ! $windows; then
    cat > line-buffer.c <<'C'
#include <stdio.h>

__attribute__((constructor)) static void line_buffer_output(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
}
C
    cc -m32 -fPIC -shared line-buffer.c -o line-buffer.so
fi

cp -as -- "$1" game
if [[ -n $windows_depot ]]; then
    cp -as --remove-destination -- "$windows_depot/." game/
fi
cd game
if [[ -n $client_archive ]]; then
    LD_LIBRARY_PATH="$observer_libraries" ldd "$adapter_test" > ../observer-links.txt
    if ! rg -Fq "libsvenvr.so => $payload/libsvenvr.so " ../observer-links.txt; then
        cat ../observer-links.txt >&2
        printf 'The UDP observer did not resolve the archived adapter.\n' >&2
        exit 1
    fi
    printf 'The UDP observer will use the archived Linux adapter.\n'
fi
plugin=svencoop/scripts/plugins/SvenVR/poses.as
mkdir -p -- "$(dirname -- "$plugin")" svencoop/logs
relay_source="$SVENVR_TEST_ROOT/server/poses.as"
plugin_entry="$SVENVR_TEST_ROOT/server/svenvr_plugins.txt"
if [[ -n $pose_archive ]]; then
    # Stream just the files the fixture uses. The archive cannot create links or outside paths.
    relay_source="$SVENVR_TEST_OUTPUT/archived-poses.as"
    plugin_entry="$SVENVR_TEST_OUTPUT/archived-plugins.txt"
    tar -xOzf "$pose_archive" "$plugin" > "$relay_source"
    tar -xOzf "$pose_archive" svenvr_plugins.txt > "$plugin_entry"
    # Insert the archive's plugin entry inside the stock list, retaining its other plugins.
    python3 - svencoop/default_plugins.txt "$plugin_entry" ../fixture.default_plugins <<'PY'
from pathlib import Path
import re
import sys

stock, snippet, out = map(Path, sys.argv[1:])
stock_text = stock.read_text(encoding="latin-1")
snippet_text = snippet.read_text(encoding="latin-1")
entry = re.fullmatch(r'\s*"plugins"\s*\{\s*(.*?)\s*\}\s*', snippet_text, re.S)
closing = list(re.finditer(r'^\s*\}(?=\s*$)', stock_text, re.M))
if not entry or not closing or stock_text[closing[-1].end():].strip():
    sys.exit("Could not insert the SvenVR entry into the stock plugin list.")
end = closing[-1].start()
out.write_text(stock_text[:end] + "\n    " + entry[1] + "\n" + stock_text[end:], encoding="latin-1")
PY
    plugin_entry=../fixture.default_plugins
    printf 'Staging the packaged pose relay with the existing Sven plugin entries.\n'
fi
rm -f -- "$plugin" svencoop/default_plugins.txt
cp -- "$relay_source" "$plugin"
cp -- "$plugin_entry" svencoop/default_plugins.txt
if [[ -n $metamod ]]; then
    mkdir -p svencoop/addons/metamod/dlls
    c++ -m32 -fPIC -shared -I"$metamod_sdk" -I"$metamod_sdk/HLSDK/common" \
        -I"$metamod_sdk/HLSDK/dlls" -I"$metamod_sdk/HLSDK/engine" -I"$metamod_sdk/HLSDK/pm_shared" \
        "$SVENVR_TEST_ROOT/tests/server_pose_messages.cpp" -o ../pose_messages.so
    sed 's@gamedll_linux .*@gamedll_linux "addons/metamod/dlls/metamod.so"@' svencoop/liblist.gam > ../fixture.liblist
    mv -- ../fixture.liblist svencoop/liblist.gam
    cp --remove-destination -- "$metamod" svencoop/addons/metamod/dlls/metamod.so
    cp --remove-destination -- ../pose_messages.so svencoop/addons/metamod/dlls/pose_messages.so
    printf 'linux addons/metamod/dlls/pose_messages.so\n' > ../fixture.plugins
    printf 'gamedll dlls/server.so\n' > ../fixture.config
    mv -- ../fixture.plugins svencoop/addons/metamod/plugins.ini
    mv -- ../fixture.config svencoop/addons/metamod/config.ini
fi
capacity=4
map=svencoop1
if [[ $movement_test == swim ]]; then
    map=svencoop2
    probe="$SVENVR_TEST_ROOT/build-linux/desktop_keyboard_test"
    if [[ ! -x $probe ]]; then
        printf 'Build the Linux desktop_keyboard_test target before running the swim fixture.\n' >&2
        exit 2
    fi
    LC_ALL=C "$probe" --swim-commands > "$plugin"
    cat -- "$SVENVR_TEST_ROOT/tests/server_swim.as" >> "$plugin"
elif [[ $movement_test == ladder ]]; then
    map=svencoop2
    cp -- "$SVENVR_TEST_ROOT/tests/server_ladder.as" "$plugin"
elif [[ -n $monado_wave ]]; then
    mapfile -t commands < "$monado_wave"
    pose_pattern='^\.svenvrpose 4( -?[0-9]{1,3}){16}$'
    if (( ${#commands[@]} != 7 )) || [[ ${commands[6]} != '.svenvrpose stop' ]]; then
        printf 'The Monado wave must contain six pose commands followed by a stop.\n' >&2
        exit 1
    fi
    for line in "${commands[@]:0:6}"; do
        if [[ ! $line =~ $pose_pattern ]]; then
            printf 'Invalid Monado pose command.\n' >&2
            exit 1
        fi
    done
    {
        printf '\nconst array<string> g_monadoCommands = {\n'
        printf '    ".svenvrmonadopose%s",\n' "${commands[@]#.svenvrpose}" | sed '$s/,$//'
        printf '};\n'
        cat "$SVENVR_TEST_ROOT/tests/server_monado_wave.as"
    } >> "$plugin"
    sed -i '/RegisterHook(Hooks::Player::PlayerSpawn/a\    g_CustomEntityFuncs.RegisterCustomEntity("SvenVRTestUsable", "svenvr_test_usable");' "$plugin"
    sed -i '/g_svenVrSprite = g_Game.PrecacheModel/a\    g_Scheduler.SetTimeout("SvenVRMonadoStart", 1.0f);' "$plugin"
    sed -i '/^void SvenVRText(/,/^}/{/message.End();/a\    SvenVRMonadoText(recipient, payload, reliable);
    }' "$plugin"
    sed -i '/^void SvenVRBeam(/,/^}/{/message.End();/a\    SvenVRMonadoCueBeam(viewer, life);
    }' "$plugin"
elif $crowd; then
    capacity=32
    cat "$SVENVR_TEST_ROOT/tests/server_crowd.as" >> "$plugin"
    sed -i '/g_svenVrSprite = g_Game.PrecacheModel/a\    g_Scheduler.SetTimeout("SvenVRCrowdStart", 1.0f);' "$plugin"
    sed -i '/^void SvenVRRelay()/,+1{/^{/a\    SvenVRCrowdBeginTick();
    }' "$plugin"
    sed -i '/^void SvenVRText(/,/^}/{/message.End();/a\    SvenVRCrowdCapture(recipient, payload, reliable);
    }' "$plugin"
else
    cat "$SVENVR_TEST_ROOT/tests/server_relay.as" >> "$plugin"
    sed -i '/g_svenVrSprite = g_Game.PrecacheModel/a\    SvenVRTestRelayBudget();' "$plugin"
    sed -i '/^void SvenVRRelay()/,+1{/^{/a\    SvenVRTestRelayBots();
    }' "$plugin"
    sed -i '/^void SvenVRText(/,/^}/{/message.End();/a\    SvenVRLabCaptureText(recipient, payload, reliable);
    }' "$plugin"
fi
find svencoop/logs -type l -delete
find . -maxdepth 2 -type l -name 'console*.log' -delete

port=27137
server_args=(-nobreakpad -nomaster -port "$port" -maxplayers "$capacity" +sv_lan 1 +developer 1 +map "$map")
if ! $windows && [[ -n $monado_wave ]]; then server_args+=(+ip 127.0.0.1); fi
if $windows; then
    log="console-$(date +%F).log"
    touch "$log"
    wine ./svends.exe -console -condebug "${server_args[@]}" > ../wine.log 2>&1 &
else
    export LD_LIBRARY_PATH="$PWD${2:+:$2}"
    log=../server.log
    touch "$log"
    mkfifo ../console
    exec 7<>../console
    LD_PRELOAD=../line-buffer.so ./svends_i686 "${server_args[@]}" <&7 > "$log" 2>&1 &
fi
server=$!
cleanup() {
    kill "$server" 2>/dev/null || true
    wait "$server" 2>/dev/null || true
    if $use_wine; then wineserver -k 2>/dev/null || true; fi
}
trap cleanup EXIT

if [[ -n $movement_test ]]; then
    for ((attempt = 1; attempt <= 300; ++attempt)); do
        if rg -q "SvenVR $movement_test (PASS|FAIL)|Plugin script compilation failed|Failed to compile|Failed to load plugin" "$log"; then break; fi
        kill -0 "$server" 2>/dev/null || break
        sleep .2
    done
    if ! rg -q "SvenVR $movement_test PASS" "$log"; then
        tail -n 80 "$log" >&2
        exit 1
    fi
    rg "SvenVR $movement_test (displacement|velocity|PASS)" "$log"
    exit
fi

if [[ -n $monado_wave ]]; then
    for ((attempt = 1; attempt <= 300; ++attempt)); do
        if rg -q 'SvenVR Monado relay (PASS|FAIL)|Failed to compile|Failed to load plugin' "$log"; then break; fi
        kill -0 "$server" 2>/dev/null || break
        sleep .2
    done
    if ! rg 'SvenVR Monado use cue PASS' "$log" || ! rg 'SvenVR Monado relay PASS' "$log"; then
        tail -n 80 "$log" >&2
        exit 1
    fi
    if ! $windows; then
        python3 "$SVENVR_TEST_ROOT/tests/check-stock-endpoint.py" "$port"
    fi
    sed -n -e 's/\r$//' -e 's/^.* SvenVR Monado TextMsg: //p' "$log" > ../monado-pose-messages.txt
    replay_mode=--stock-monado
    recording=../monado-pose-messages.txt
    if [[ -n $metamod ]]; then
        replay_mode=--stock-monado-textmsg
        recording=../engine-textmsg.bin
        python3 - "$log" ../monado-pose-messages.txt "$recording" <<'PY'
import re
import sys
from pathlib import Path

log = Path(sys.argv[1]).read_bytes()
wave = Path(sys.argv[2]).read_bytes().splitlines()
captured = re.findall(rb"SvenVR engine TextMsg: (\d+) (\d+) ([0-9a-f]+)\r?$", log, re.MULTILINE)
if b"SvenVR engine TextMsg FAIL" in log or len(wave) != 7 or len(captured) != 9:
    raise SystemExit("Expected engine capability and subscription replies, six poses and one reset")

expected = [(b"1", b"1", b"SVCP4"), (b"2", b"8", b"SVIA 11800")]
expected.extend((b"2", b"1" if index == 6 else b"8", payload) for index, payload in enumerate(wave))
recording = bytearray()
for index, ((recipient, delivery, hex_payload), (slot, kind, script_payload)) in enumerate(zip(captured, expected)):
    payload = bytes.fromhex(hex_payload.decode("ascii"))
    if recipient != slot or delivery != kind or payload != b"\x02" + script_payload + b"\0" or len(payload) > 128:
        raise SystemExit(f"Wrong destination, framing, or content in engine TextMsg {index + 1}")
    if slot == b"2":
        recording.append(len(payload))
        recording.extend(payload)
Path(sys.argv[3]).write_bytes(recording)
print("Verified capability and subscription replies, six unreliable poses and one reliable reset at Sven's engine send API.")
PY
    fi
    export LD_LIBRARY_PATH="$PWD${2:+:$2}"
    replay=("${observer[@]}" "$replay_mode" "$recording")
    "${replay[@]}" svencoop/models/player/gordon/gordon.mdl svencoop/models/p_egon.mdl
    if $full_roster; then
        shopt -s nullglob
        replay_roster "${replay[@]}"
    fi
    exit
fi

if $crowd; then
    for ((attempt = 1; attempt <= 300; ++attempt)); do
        if rg -q 'SvenVR crowd lab (PASS|FAIL)|Plugin script compilation failed|Failed to compile|Failed to load plugin' "$log"; then break; fi
        kill -0 "$server" 2>/dev/null || break
        sleep .2
    done
    if ! rg 'SvenVR crowd lab PASS' "$log"; then
        tail -n 80 "$log" >&2
        exit 1
    fi
    for viewer in 1 2; do
        sed -n -e 's/\r$//' -e "s/^.* SvenVR crowd TextMsg $viewer: //p" "$log" > "../crowd-$viewer.txt"
    done
    if [[ -n $metamod ]]; then
        python3 - "$log" ../crowd-1.txt ../crowd-2.txt <<'PY'
import re
import sys
from pathlib import Path

log = Path(sys.argv[1]).read_bytes()
if b"SvenVR engine TextMsg FAIL" in log:
    raise SystemExit("Crowd relay sent an incorrectly framed engine TextMsg")
captured = set(re.findall(rb"SvenVR engine TextMsg: ([12]) (\d+) ([0-9a-f]+)\r?$", log, re.MULTILINE))
for recipient, path in enumerate(sys.argv[2:], 1):
    recorded = Path(path).read_bytes().splitlines()
    if len(recorded) != 62:
        raise SystemExit(f"Expected 62 captured poses for viewer {recipient}")
    for pose in recorded:
        expected = (str(recipient).encode(), b"8", (b"\x02" + pose + b"\0").hex().encode())
        if expected not in captured:
            raise SystemExit(f"Engine TextMsg missing or routed incorrectly for viewer {recipient}")
print("Verified both viewers' compact payloads and destinations at Sven's engine send API.")
PY
    fi
    export LD_LIBRARY_PATH="$PWD${2:+:$2}"
    "${observer[@]}" --stock-crowd 1 ../crowd-1.txt ../crowd-2.txt
    "${observer[@]}" --stock-crowd 2 ../crowd-2.txt ../crowd-1.txt
    exit
fi

map_started=false
for ((attempt = 1; attempt <= 475; ++attempt)); do
    if rg -q 'SvenVR subscription check lab (PASS|FAIL)|SvenVR budget test FAIL|SvenVR capability lab FAIL|SvenVR submission lab FAIL|SvenVR server relay lab FAIL|Failed to compile|Failed to load plugin' "$log"; then
        break
    fi
    kill -0 "$server" 2>/dev/null || break
    if ! $windows && ! $map_started && rg -q 'Started map "svencoop1"' "$log"; then
        printf 'as_plugins\n' >&7
        map_started=true
    fi
    if ! $windows && (( attempt == 25 )) && ! rg -q 'Allowed on "svencoop1"' "$log"; then
        printf 'map svencoop1\n' >&7
    fi
    sleep .2
done

if rg -q "Registering hook: module 'SvenVR', hook 'ClientDisconnect'" "$log" &&
   rg 'SvenVR budget test PASS: 31 decimal senders' "$log" &&
   rg 'SvenVR budget test PASS: 31 compact senders' "$log" &&
   rg 'SvenVR capability lab PASS' "$log" &&
   rg 'SvenVR early stop lab PASS' "$log" &&
   rg 'SvenVR submission lab PASS' "$log" &&
   rg 'SvenVR server relay lab PASS' "$log" &&
   rg 'SvenVR death reset lab PASS' "$log" &&
   rg 'SvenVR subscription check lab PASS' "$log" &&
   kill -0 "$server" 2>/dev/null; then
    cat "$relay_source" "$SVENVR_TEST_ROOT/tests/server_reload.as" > "$plugin.next"
    sed -i '/RegisterHook(Hooks::Player::PlayerSpawn/a\    g_Scheduler.SetTimeout("SvenVRLabReloaded", 0.5f);' "$plugin.next"
    sed -i '/g_svenVrSprite = g_Game.PrecacheModel/a\    if (g_Engine.mapname == "svencoop2") g_Scheduler.SetTimeout("SvenVRLabCheckNextMap", 1.0f);' "$plugin.next"
    sed -i '/^void SvenVRText(/,/^}/{/message.End();/a\    SvenVRLabCaptureReload(recipient, payload, reliable);
}' "$plugin.next"
    if $same_map; then
        sed -i 's/svencoop2/svencoop1/g' "$plugin.next"
        export SVENVR_TEST_SAME_MAP=1
    fi
    mv -- "$plugin.next" "$plugin"
    for ((attempt = 1; attempt <= 375; ++attempt)); do
        if rg -q 'SvenVR (live reload|slot reuse|visibility|lifecycle) lab FAIL|SvenVR map transition lab (PASS|FAIL)|Failed to compile|Failed to load plugin' "$log"; then
            break
        fi
        kill -0 "$server" 2>/dev/null || break
        sleep .2
    done
    if rg 'SvenVR live reload lab PASS' "$log" && rg 'SvenVR slot reuse lab PASS' "$log" &&
       rg 'SvenVR visibility lab PASS' "$log" && rg 'SvenVR expired stop lab PASS' "$log" &&
       rg 'SvenVR lifecycle lab PASS' "$log" &&
       rg 'SvenVR map transition lab PASS' "$log" &&
       kill -0 "$server" 2>/dev/null; then
        sed -n -e 's/\r$//' -e 's/^.* SvenVR test TextMsg: //p' "$log" > ../server-pose-messages.txt
        models=(
            svencoop/models/player/gordon/gordon.mdl svencoop/models/p_egon.mdl
            svencoop/models/player/barney/barney.mdl svencoop/models/p_2uzis.mdl
            svencoop/models/player/gina/gina.mdl svencoop/models/p_crossbow.mdl
        )
        export LD_LIBRARY_PATH="$PWD${2:+:$2}"
        replay=("${observer[@]}" --stock-relay ../server-pose-messages.txt)
        "${replay[@]}" "${models[@]}"
        SVENVR_TEST_SILENT_RELOAD=1 "${replay[@]}" "${models[@]}"
        if $full_roster; then
            shopt -s nullglob
            replay_roster "${replay[@]}"
        fi
        exit 0
    fi
fi
if $windows; then tail -20 ../wine.log >&2; fi
tail -n 100 "$log" >&2
exit 1
