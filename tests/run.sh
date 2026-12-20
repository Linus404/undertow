#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
inc=${CLAP_INCLUDE:-"vendor/clap/include"}
tmp=$(mktemp -d)
cleanup() {
    if [[ -n ${server:-} ]]; then kill "$server" || true; fi
    rm -rf "$tmp"
}
trap cleanup EXIT
g++ -std=c++20 -O3 -ffp-contract=off tests/verify.cpp -o "$tmp/verify" $(pkg-config --cflags --libs cairo)
"$tmp/verify"
g++ -std=c++20 -O2 -I"$inc" tests/host.cpp -o "$tmp/host" -lX11 -ldl
Xvfb -displayfd 3 -screen 0 1280x900x24 -nolisten tcp 3>"$tmp/display" &
server=$!
for i in {1..100}; do
    if [[ -s "$tmp/display" ]]; then break; fi
    sleep .05
done
test -s "$tmp/display"
DISPLAY=":$(cat "$tmp/display")" "$tmp/host"
