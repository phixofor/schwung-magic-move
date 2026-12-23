#!/bin/sh
# Builds dsp.so for Move (aarch64 Linux), tests everything, and packs magic-move-module.tar.gz.
# Needs a C compiler, node, curl, `pip install ziglang`, playwright-core or playwright on NODE_PATH with a
# Chromium (or CHROME=path/to/chrome), and Schwung's sources: ./build.sh path/to/schwung/src/
set -e
cd "$(dirname "$0")"
mkdir -p build
rm -f build/failed build/test-*.txt
ZIG="${PYTHON:-python3} -m ziglang cc -target aarch64-linux-gnu.2.17"
FLAGS="-std=gnu11 -Wall -Wextra -fvisibility=hidden -Isrc -Ibuild/mbedtls-3.6.8/include"
TLS='-DMBEDTLS_CONFIG_FILE="tls_config.h"'
./tls.sh native ${CC:-cc}
./tls.sh move $ZIG

$ZIG $FLAGS "$TLS" -O2 -s -shared -fPIC -Wl,--gc-sections src/magic_move.c build/tls-move.a -lm -lpthread -o magic-move/dsp.so || touch build/failed &
${CC:-cc} $FLAGS "$TLS" -O2 tests/fx.c build/tls-native.a -lm -lpthread -o build/fx || touch build/failed &
SAFE="-O1 -g -fsanitize=address,undefined"
${CC:-cc} $FLAGS "$TLS" $SAFE -DPORT=7543 tests/host.c build/tls-native.a -lm -lpthread -o build/host || touch build/failed &
${CC:-cc} $FLAGS "$TLS" $SAFE tests/fuzz.c build/tls-native.a -lm -lpthread -o build/fuzz || touch build/failed &
wait
[ ! -e build/failed ]
timeout 60 build/fx > build/test-fx.txt 2>&1 || touch build/failed &
timeout 60 build/fuzz > build/test-fuzz.txt 2>&1 || touch build/failed &
timeout 90 node tests/rtc.mjs build/host > build/test-rtc.txt 2>&1 || touch build/failed &
timeout 60 node tests/page.mjs > build/test-page.txt 2>&1 || touch build/failed &
timeout 60 node tests/ui.mjs "$1" > build/test-ui.txt 2>&1 || touch build/failed &
wait
cat build/test-*.txt
[ ! -e build/failed ]
cp LICENSE magic-move/
tar --owner=0 --group=0 -czf magic-move-module.tar.gz magic-move
