#!/usr/bin/env bash
# Cross-compile a standalone x86-64 Windows CLAP with LLVM-MinGW.
set -euo pipefail
cd "$(dirname "$0")"
inc=${CLAP_INCLUDE:-vendor/clap/include}
test -f "$inc/clap/clap.h" || { echo 'Set CLAP_INCLUDE to the CLAP headers.' >&2; exit 1; }
out=build/windows
mkdir -p "$out"
compile=("${CXX:-x86_64-w64-mingw32-clang++}" -std=c++20 -static -DNOMINMAX -O3 -Wall -Wextra -Werror -ffp-contract=off -I"$inc")
"${compile[@]}" -shared plugin.cpp -o "$out/Undertow.clap" -lgdiplus -lcomctl32 -lgdi32 -luser32 -s
"${compile[@]}" tests/host.cpp -o "$out/host.exe" -lgdi32 -luser32
