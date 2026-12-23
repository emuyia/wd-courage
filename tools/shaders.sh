#!/bin/sh
cd "$(dirname "$0")/.." || exit 1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

export WINEDEBUG=-all WINEPREFIX="${WINEPREFIX:-$tmp/prefix}"
x86_64-w64-mingw32-gcc -O2 -Wall -o "$tmp/shaders.exe" tools/shaders.c || exit 1
"${WINE:-wine}" "$tmp/shaders.exe" > "$tmp/shaders.txt" || exit 1
tr -d '\r' < "$tmp/shaders.txt" > "$tmp/shaders.h"
[ -s "$tmp/shaders.h" ] && mv "$tmp/shaders.h" src/shaders.h
