#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=${1:-test-out}
mkdir -p "$out"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -DHALO_FAST_LIGHT -DHALO_SCANLINE \
    -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tools/bench_speed.cpp \
    main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/bench-speed"
"$out/bench-speed"
