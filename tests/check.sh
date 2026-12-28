#!/bin/bash
# Host-only checks. No serial connection, device or personal logs required.
set -eu
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
out=$(cd "$out" && pwd)
bash tests/run.sh "$out"
bash tests/link86.sh "$out"
lib=$PWD/components/teslable
flags=(-std=c++20 -Wall -Wextra -Werror -O2 -Imain "-I$lib/generated/include" "-I$lib/nanopb")
src=(main/{ui,paint,dials,render,idle83,sheets}.cpp)
clang++ "${flags[@]}" ${CHECKFLAGS:-} tests/transitions.cpp "${src[@]}" -o "$out/transitions"
"$out/transitions"
clang++ "${flags[@]}" ${CHECKFLAGS:-} tests/park86.cpp "${src[@]}" "$out"/pb/*.o -o "$out/park86"
"$out/park86"
python3 tests/reader.py
bash tests/flicker87.sh "$PWD" "$out/flicker"
bash tests/ambient89.sh "$out/ambient"
