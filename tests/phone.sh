#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=${1:-test-out}
mkdir -p "$out"
lvgl=managed_components/lvgl__lvgl
set --
if [ -f "$lvgl/src/libs/qrcode/qrcodegen.c" ]; then
    cc -std=c11 -O2 -DLV_CONF_SKIP -DLV_USE_QRCODE=1 -c "$lvgl/src/libs/qrcode/qrcodegen.c" -o "$out/qr.o"
    set -- -DTEST_LVGL_QR -DLV_CONF_SKIP -DLV_USE_QRCODE=1 -isystem "$lvgl" "$out/qr.o"
fi
c++ -std=c++20 -O2 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src \
    "$@" tests/phone.cpp render/halo_a3d/halo.cpp main/ui.cpp main/paint.cpp main/faces.cpp \
    main/facepack.cpp main/motion.cpp main/glass.cpp -o "$out/phone-test"
"$out/phone-test" "$out"
