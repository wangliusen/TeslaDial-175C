#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:-$(mktemp -d)}"
mkdir -p "$out"
python3 tools/standby.py
# The test uses a synthetic trace by default. A compatible local capture is optional.
python3 - "$out/als89.csv" <<'PYTEST'
import sys
with open(sys.argv[1], "w") as out:
    print("ms,phase,index,gain,integration_ms,als,white,lux,saturated", file=out)
    for i in range(220):
        raw = (975 if i < 105 else 2700 if i < 151 else 420) + i % 7
        print(f"{i*141},4,{i},1,100,{raw},0,{raw*0.0672:.3f},0", file=out)
PYTEST
clang++ -std=c++20 -Wall -Wextra -Werror -Imain -O1 -g -fsanitize=address,undefined \
  -fno-sanitize-recover=all -fno-omit-frame-pointer tests/ambient89.cpp \
  main/{ui,paint,dials,render,idle83,sheets}.cpp -o "$out/ambient89"
"$out/ambient89" "${2:-$out/als89.csv}" "$out/als89-replay.csv" main/movies.bin
