#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=${1:-test-out}
mkdir -p "$out"
c++ -O2 -std=c++20 -Wall -Wextra -Werror -I main -I render/halo_a3d -isystem third_party/a3d/src render/halo_a3d/halo.cpp tools/playback.cpp main/ui.cpp main/faces.cpp main/facepack.cpp main/paint.cpp main/glass.cpp main/motion.cpp -o "$out/playback"
"$out/playback" | ffmpeg -nostdin -v error -y -f rawvideo -pix_fmt rgb24 -video_size 576x720 -framerate 25 -i - -an -c:v libx264 -crf 14 -pix_fmt yuv420p -movflags +faststart "$out/motion.mp4"
test "$(ffprobe -v error -select_streams v:0 -show_entries stream=nb_frames -of default=nk=1:nw=1 "$out/motion.mp4")" = 300
ffmpeg -nostdin -v error -y -i "$out/motion.mp4" -filter_complex "fps=15,scale=416:520:flags=lanczos,split[v][p];[p]palettegen=stats_mode=full[pal];[v][pal]paletteuse=dither=bayer:bayer_scale=3" -loop 0 "$out/motion.gif"
