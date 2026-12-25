#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
src="$PWD"
python3 tools/standby.py
out="${1:-$(mktemp -d -t td80tests)}"
mkdir -p "$out"
echo "$out"
clang++ -std=c++20 -Wall -Wextra -Werror -Imain -O2 ${CHECKFLAGS:-} tests/bench.cpp main/{ui,paint,dials,render,idle83,sheets}.cpp -o "$out/bench"
cd "$out"
./bench "$src/main/movies.bin" "$src/main/idle83.bin"
