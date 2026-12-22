#!/usr/bin/env bash
# Run in scripts/run-isolated-test.sh with the Linux installer and stock game paths.
set -euo pipefail
: "${SVENVR_TEST_OUTPUT:?Use the isolated test runner}"
installer=$1
source_game=$2
library="$SVENVR_TEST_OUTPUT/test library"
root="$HOME/.local/share/Steam"
game="$library/steamapps/common/Sven Co-op"
mkdir -p "$root/steamapps" "$game/svencoop/cl_dlls"
printf '"libraryfolders"\n{\n "0"\n {\n "path" "%s"\n }\n}\n' "$library" > "$root/steamapps/libraryfolders.vdf"
printf '"installdir" "Sven Co-op"\n' > "$library/steamapps/appmanifest_225840.acf"
for file in svencoop_linux hw.so svencoop/cl_dlls/client.so svencoop.sh; do
    cp -p "$source_game/$file" "$game/$file"
done
if [[ -f "$source_game/svencoop.svenvr-original.sh" ]]; then
    cp -p "$source_game/svencoop.svenvr-original.sh" "$game/svencoop.sh"
fi
cp -p "$game/svencoop.sh" stock-launcher
"$installer" </dev/null
cmp stock-launcher "$game/svencoop.svenvr-original.sh"
test -x "$game/svenvr/steam-entry-linux.sh"
test -x "$game/svencoop.sh"
echo keep > "$game/svenvr/user.cfg"
# A Steam verification can restore the original launcher.
cp stock-launcher "$game/svencoop.sh"
"$installer" --offline
grep -Fq 'svenvr/steam-entry-linux.sh' "$game/svencoop.sh"
# A deleted file is restored, and a deleted folder still permits stock play and reinstalling.
rm "$game/svenvr/libsvenvr.so"
"$installer" --offline
test -f "$game/svenvr/libsvenvr.so"
rm -r "$game/svenvr"
printf 'printf "%%s\n" "${GAMEEXE:-stock}"\n' > "$game/svencoop.svenvr-original.sh"
test "$("$game/svencoop.sh")" = stock
cp -p stock-launcher "$game/svencoop.svenvr-original.sh"
"$installer" --offline
cmp stock-launcher "$game/svencoop.svenvr-original.sh"
test -f "$game/svenvr/libsvenvr.so"
# Wrappers from earlier releases are recognized without a receipt.
rm -r "$game/svenvr"
printf '%s\n' '#!/usr/bin/env bash' 'export GAMEEXE="${GAMEEXE:-svenvr/steam-entry-linux.sh}"' \
    'exec bash "$(dirname -- "$0")/svencoop.svenvr-original.sh" "$@"' > "$game/svencoop.sh"
"$installer" --offline
echo keep > "$game/svenvr/user.cfg"
# Substitute the original script with an argument recorder, never launching the game.
cat > "$game/svencoop.svenvr-original.sh" <<'SH'
printf '%s|%s|%s\n' "$GAMEEXE" "$1" "$2"
SH
test "$("$game/svencoop.sh" 'two words' +console)" = 'svenvr/steam-entry-linux.sh|two words|+console'
test "$(GAMEEXE=svencoop_linux "$game/svencoop.sh")" = 'svencoop_linux||'
if "$installer" --offline; then exit 1; fi
cp -p stock-launcher "$game/svencoop.svenvr-original.sh"
"$installer" uninstall --yes
cmp stock-launcher "$game/svencoop.sh"
test ! -e "$game/svencoop.svenvr-original.sh"
test ! -e "$game/svenvr/libsvenvr.so"
grep -qx keep "$game/svenvr/user.cfg"
echo 'Fresh install, verify repair, argument forwarding, backup protection and uninstall passed.'
