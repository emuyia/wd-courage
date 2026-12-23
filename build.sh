#!/bin/sh
cd "$(dirname "$0")" || exit 1
x86_64-w64-mingw32-gcc -shared -O2 -s -Wall -static-libgcc $CFLAGS \
    -o openvr_api.dll src/*.c -luser32 -lgdi32 -lwinmm
