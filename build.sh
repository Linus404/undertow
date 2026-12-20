#!/bin/bash
set -eu
cd "$(dirname "$0")"
inc=${CLAP_INCLUDE:-"vendor/clap/include"}
test -f "$inc/clap/clap.h" || { echo 'Set CLAP_INCLUDE to the CLAP headers.' >&2; exit 1; }
g++ -std=c++20 -pthread -O3 -Wall -Wextra -Werror -ffp-contract=off -I"$inc" -shared -fPIC -fvisibility=hidden plugin.cpp -o Undertow.clap $(pkg-config --cflags --libs x11 cairo-xlib)
