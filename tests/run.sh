#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=${1:-test-out}
mkdir -p "$out"
sh tests/phone.sh "$out"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/matrix.cpp main/paint.cpp main/faces.cpp main/facepack.cpp main/glass.cpp -o "$out/matrix-test"
"$out/matrix-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -DTEST_INCREMENTAL -I main tests/retro.cpp main/paint.cpp main/glass.cpp -o "$out/retro-test"
"$out/retro-test"
c++ -std=c++17 -O3 -Wall -Wextra -Werror -I main tests/panel.cpp -o "$out/panel-test"
"$out/panel-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main tests/rotation.cpp main/glass.cpp -o "$out/rotation-test"
"$out/rotation-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main tests/pointer.cpp main/glass.cpp -o "$out/pointer-test"
"$out/pointer-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -DHALO_FAST_LIGHT -DHALO_SCANLINE -DTEST_INCREMENTAL \
    -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/hud.cpp \
    main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/hud-test"
"$out/hud-test" "$out/hud.ppm"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -DHALO_FAST_LIGHT -DHALO_SCANLINE \
    -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/jade.cpp \
    main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/jade-test"
"$out/jade-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -DHALO_FAST_LIGHT -DHALO_SCANLINE \
    -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/speed.cpp \
    main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/speed-test"
"$out/speed-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp -I components/teslable/generated/include -I components/teslable/nanopb tests/host.cpp main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/dial-test"
"$out/dial-test" "$out"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/motion.cpp main/ui.cpp main/paint.cpp main/faces.cpp main/facepack.cpp main/motion.cpp main/glass.cpp -o "$out/motion-test"
"$out/motion-test" "$out"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/demo.cpp main/ui.cpp main/paint.cpp main/faces.cpp main/facepack.cpp main/motion.cpp main/glass.cpp -o "$out/demo-test"
"$out/demo-test" "$out"
c++ -std=c++17 -O2 -fno-exceptions -fno-rtti -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/halo_a3d.cpp -o "$out/halo-test"
"$out/halo-test"
c++ -std=c++17 -O3 -ffast-math -DHALO_FAST_LIGHT -Wall -Wextra -Werror -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/halo_a3d.cpp -o "$out/halo-s3-test"
"$out/halo-s3-test"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -DHALO_FAST_LIGHT -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/halo_device.cpp main/ui.cpp main/paint.cpp main/facepack.cpp main/faces.cpp main/motion.cpp main/glass.cpp -o "$out/device-test"
"$out/device-test"
if command -v node >/dev/null 2>&1; then
    python3 tools/round_font.py --check
    node tools/faces.cjs --check
    node faces/test.cjs "$out/packets"
    c++ -std=c++20 -O2 -Wall -Wextra -Werror -I tests/face_mock -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/faces.cpp main/face_device.cpp main/ui.cpp main/paint.cpp main/faces.cpp main/facepack.cpp main/motion.cpp main/glass.cpp -o "$out/pack-test"
    "$out/pack-test" "$out/packets"
    c++ -std=c++20 -O2 -DTEST_INCREMENTAL -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tests/kinetic.cpp main/paint.cpp main/faces.cpp main/facepack.cpp -o "$out/kinetic-test"
    "$out/kinetic-test" "$out/packets"
fi
if command -v magick >/dev/null 2>&1; then
    cd "$out"
    magick welcome.ppm vin.ppm check.ppm -bordercolor "#161c21" -border 12 +append top.png
    magick card.ppm demo.ppm menu.ppm -bordercolor "#161c21" -border 12 +append bottom.png
    magick top.png bottom.png -append -strip preview.png
    magick halo-88.ppm halo-range.ppm halo-r.ppm -bordercolor "#161c21" -border 12 +append halo-row.png
    magick jade-88.ppm jade-range.ppm jade-r.ppm -bordercolor "#161c21" -border 12 +append jade-row.png
    magick halo-row.png jade-row.png -append -strip drive-energy.png
    magick config03.ppm motion.ppm align.ppm -bordercolor "#161c21" -border 12 +append controls.png
    magick swing-left.ppm g-live.ppm swing-right.ppm -bordercolor "#161c21" -border 12 +append turns.png
    magick controls.png turns.png -append -strip motion.png
fi
