#!/usr/bin/env bash
set -euo pipefail

if [[ -z ${SVENVR_TEST_ROOT:-} || $PWD != "${SVENVR_TEST_OUTPUT:-}" ||
      -e /dev/dri || -e /dev/nvidiactl || -e /dev/kfd ]]; then
    printf 'Run this test through scripts/run-isolated-test.sh.\n' >&2
    exit 2
fi
if [[ $# -lt 3 || $# -gt 4 || $1 != /* || $2 != /* || $3 != /* ||
      ! -x $1/svends_i686 || ! -r $2 || ! -r $3/include/meta_api.h ]]; then
    printf 'Usage: %s /path/to/Sven /path/to/metamod.so /path/to/Metamod-source [library-path]\n' "$0" >&2
    exit 2
fi
stock=$1
metamod=$2
sdk=$3/include

c++ -m32 -shared -fPIC -I"$SVENVR_TEST_ROOT/src" -I"$sdk" -I"$sdk/HLSDK/common" \
    -I"$sdk/HLSDK/dlls" -I"$sdk/HLSDK/engine" -I"$sdk/HLSDK/pm_shared" \
    "$SVENVR_TEST_ROOT/tests/server_throw.cpp" -o fixture.so
cat > line-buffer.c <<'EOF'
#include <stdio.h>
__attribute__((constructor)) static void line_buffer_output(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
}
EOF
cc -m32 -fPIC -shared line-buffer.c -o line-buffer.so

cp -as -- "$stock" game
cd game
mkdir -p svencoop/logs svencoop/scripts/plugins/SvenVR svencoop/addons/metamod/dlls
sed 's@^gamedll_linux .*@gamedll_linux "addons/metamod/dlls/metamod.so"@' svencoop/liblist.gam > ../fixture.liblist
rm -f svencoop/liblist.gam svencoop/addons/metamod/{plugins,config}.ini \
    svencoop/addons/metamod/dlls/{metamod,fixture}.so \
    svencoop/default_plugins.txt svencoop/scripts/plugins/SvenVR/poses.as
mv ../fixture.liblist svencoop/liblist.gam
cp "$metamod" svencoop/addons/metamod/dlls/metamod.so
cp ../fixture.so svencoop/addons/metamod/dlls/fixture.so
printf 'linux addons/metamod/dlls/fixture.so\n' > svencoop/addons/metamod/plugins.ini
printf 'gamedll dlls/server.so\n' > svencoop/addons/metamod/config.ini
cp "$SVENVR_TEST_ROOT/server/svenvr_plugins.txt" svencoop/default_plugins.txt
cp "$SVENVR_TEST_ROOT/tests/server_throw.as" svencoop/scripts/plugins/SvenVR/poses.as
find svencoop/logs -type l -delete
find . -maxdepth 2 -type l -name 'console*.log' -delete

export LD_LIBRARY_PATH="$PWD${4:+:$4}"
mkfifo ../console
exec 7<>../console
LD_PRELOAD=../line-buffer.so ./svends_i686 -nobreakpad -nomaster -port 27137 -maxplayers 4 \
    +sv_lan 1 +developer 1 +map svencoop1 <&7 > ../server.log 2>&1 &
server=$!
trap 'kill "$server" 2>/dev/null || true; wait "$server" 2>/dev/null || true' EXIT
for ((attempt = 0; attempt < 450; ++attempt)); do
    if rg -q 'THROW PROBE (PASS|FAIL)|compilation failed|Not allowed:' ../server.log; then break; fi
    kill -0 "$server" 2>/dev/null || break
    sleep .2
done
if ! rg 'THROW PROBE PASS' ../server.log; then
    tail -n 65 ../server.log >&2
    exit 1
fi
rg 'THROW FIXTURE: phase' ../server.log
