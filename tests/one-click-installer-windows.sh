#!/usr/bin/env bash
# Run in scripts/run-isolated-test.sh --x11 with the Windows installer and stock Windows depot paths.
set -euo pipefail
: "${SVENVR_TEST_OUTPUT:?Use the isolated test runner}"
: "${DISPLAY:?Use the --x11 option of the isolated test runner}"
installer=$1
depot=$2
export WINEPREFIX="$SVENVR_TEST_OUTPUT/wine" WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
trap 'wineserver -k || true' EXIT
wineboot -i >/dev/null 2>&1
steam="$WINEPREFIX/drive_c/Games/Steam"
game="$steam/steamapps/common/Sven Co-op"
mkdir -p "$game/svencoop/cl_dlls"
for file in svencoop.exe hw.dll SDL2.dll svencoop/cl_dlls/client.dll; do
    cp "$depot/$file" "$game/$file"
done
printf '"installdir" "Sven Co-op"\n' > "$steam/steamapps/appmanifest_225840.acf"
wine reg add 'HKCU\Software\Valve\Steam' /v SteamPath /t REG_SZ /d 'c:/Games/Steam' /f >/dev/null
receipt="$game/svenvr/install-receipt.json"
run() { wine "$installer" "$@" | tr -d '\r'; }

# A double click installs without a console prompt, then shows a message box.
wine "$installer" </dev/null >double-click.log 2>&1 &
clicked=$!
for _ in $(seq 100); do
    grep -q 'is installed' double-click.log && break
    kill -0 "$clicked" 2>/dev/null || break
    sleep .2
done
grep -q 'is installed' double-click.log || { cat double-click.log; exit 1; }
wine taskkill /f /im "$(basename "$installer")" >/dev/null 2>&1 || true
wait "$clicked" || true
test -f "$receipt"
cmp "$depot/SDL2.dll" "$game/svenvr_stock_sdl2.dll"
if cmp -s "$depot/SDL2.dll" "$game/SDL2.dll"; then exit 1; fi
cp "$game/SDL2.dll" adapter.dll

# A Steam verification restores the stock library. Deleted files and folders are repaired.
cp "$depot/SDL2.dll" "$game/SDL2.dll"
rm "$game/openxr_loader.dll"
run install --offline --yes
cmp adapter.dll "$game/SDL2.dll"
test -f "$game/openxr_loader.dll"
rm -r "$game/svenvr"
run install --offline --yes
test -f "$receipt"
# Another mod's library stays in place.
echo other > "$game/SDL2.dll"
if run install --offline --yes; then exit 1; fi
grep -qx other "$game/SDL2.dll"
cp adapter.dll "$game/SDL2.dll"
run uninstall --yes
cmp "$depot/SDL2.dll" "$game/SDL2.dll"
test ! -e "$game/openxr_loader.dll"
test ! -e "$receipt"
echo 'Windows one-click install, repair, foreign library protection and uninstall passed.'
