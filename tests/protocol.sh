#!/bin/sh
set -eu
# Use the same Mbed TLS source revision as ESP-IDF. Native compiler and zlib required.
: "${IDF_PATH:?Set IDF_PATH to ESP-IDF v5.5.5}"
cd "$(dirname "$0")/.."
dir=${1:-test-out}
mkdir -p "$dir/pb"
mbed="$IDF_PATH/components/mbedtls/mbedtls"
cmake -G Ninja -S "$mbed" -B "$dir/mbed-host" -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DMBEDTLS_FATAL_WARNINGS=OFF -DGEN_FILES=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build "$dir/mbed-host" --target mbedcrypto
lib=components/teslable
for c in "$lib"/generated/src/*.c "$lib"/generated/src/google/protobuf/*.c "$lib"/nanopb/*.c; do
    cc -O1 -I"$lib/generated/include" -I"$lib/nanopb" -c "$c" -o "$dir/pb/$(basename "$c").o"
done
c++ -std=c++20 -O1 -DTESLA_BLE_LOG_LEVEL=0 -DTESLABLE_HAS_ZLIB=1 -I"$mbed/include" -I"$lib/include" -I"$lib/generated/include" -I"$lib/nanopb" "$lib"/src/*.cpp tests/protocol.cpp "$dir"/pb/*.o "$dir/mbed-host/library/libmbedcrypto.a" -lz -o "$dir/check-protocol"
"$dir/check-protocol"
