#!/bin/sh
# Host-only comparisons of the ESP32-S3 rendering paths. No device or IDF needed.
set -eu
cd "$(dirname "$0")/.."
out=${1:-test-out}
mkdir -p "$out"
c++ -std=c++20 -O3 -ffast-math -Wall -Wextra -Werror -DHALO_FAST_LIGHT \
    -I main -I render/halo_a3d -isystem third_party/a3d/src \
    render/halo_a3d/halo.cpp tests/halo_compare.cpp -o "$out/compare"
"$out/compare"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -DHALO_FAST_LIGHT -DHALO_SCANLINE \
    -I main -I render/halo_a3d -isystem third_party/a3d/src \
    render/halo_a3d/halo.cpp tests/halo_device.cpp main/ui.cpp main/paint.cpp main/facepack.cpp \
    main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/device-scanline"
"$out/device-scanline"
