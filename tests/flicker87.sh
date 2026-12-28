#!/bin/bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="$2"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
cd "$1"
# Exercise the production speed selection in Link::publish(), with a synthetic clock.
sed -n '/^        state_\.drive = state_\.stage == Stage::Live .*road66::display/,/^        state_\.phone = {};/p' main/link.cpp > "$out/publish.inc"
grep -q 'expiredLead' "$out/publish.inc"
clang++ -std=c++20 -O2 -g -Wall -Wextra -Werror -Imain -I"$out" \
  ${CHECKFLAGS:-} "$here/replay.cpp" main/{ui,paint,dials,render,idle83,sheets}.cpp -o "$out/replay"
"$out/replay" "$out" "${3:-after}"
