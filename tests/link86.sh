#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}
mkdir -p "$out"
out=$(cd "$out" && pwd)
lib=$PWD/components/teslable
opts=("-I$lib/generated/include" "-I$lib/nanopb")
mkdir -p "$out/pb"
( cd "$out/pb"
  clang -std=c11 -O2 "${opts[@]}" ${CHECKFLAGS:-} -c "$lib"/nanopb/pb_*.c "$lib"/generated/src/*.c "$lib"/generated/src/google/protobuf/timestamp.pb.c )
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Imain "${opts[@]}" ${CHECKFLAGS:-} tests/link86.cpp main/{ui,paint,dials,render,idle83,sheets}.cpp "$out"/pb/*.o -o "$out/link86"
shift || :
"$out/link86" "$@"
