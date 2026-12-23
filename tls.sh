#!/bin/sh
# Fetches Mbed TLS and compiles it into build/tls-NAME.a: ./tls.sh NAME COMPILER...
set -e
cd "$(dirname "$0")"
V=3.6.8 SHA=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
NAME=$1; shift
mkdir -p build
if [ ! -d build/mbedtls-$V ]; then
  curl -fsSL -o build/mbedtls.tar.bz2 https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$V/mbedtls-$V.tar.bz2
  echo "$SHA  build/mbedtls.tar.bz2" | sha256sum -c --quiet
  tar -xjf build/mbedtls.tar.bz2 -C build --no-same-owner
fi
KEY=$(cat tls.sh src/tls_config.h | sha256sum)
[ "$(cat build/tls-$NAME.key 2>/dev/null)" = "$KEY" ] && exit 0
rm -rf build/tls-$NAME build/tls-$NAME.a; mkdir build/tls-$NAME
n=0
for c in build/mbedtls-$V/library/*.c; do
  "$@" -c -Os -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -Isrc -Ibuild/mbedtls-$V/include \
    '-DMBEDTLS_CONFIG_FILE="tls_config.h"' "$c" -o build/tls-$NAME/$(basename $c .c).o &
  n=$((n + 1)); [ $((n % 4)) -ne 0 ] || wait
done
wait
[ $(ls build/tls-$NAME/*.o | wc -l) -eq $n ]
ar rcs build/tls-$NAME.a build/tls-$NAME/*.o
echo "$KEY" > build/tls-$NAME.key
