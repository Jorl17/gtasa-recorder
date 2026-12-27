#!/bin/sh
# Builds AppRecipes.Recorder.asi and its test. The compilers of llvm-mingw must be in PATH.
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-clang -O2 -Wall -Wextra -Werror -shared -static -s -o AppRecipes.Recorder.asi recorder.c -lpsapi
i686-w64-mingw32-clang -O1 -Wall -Wextra -static -Wl,--image-base,0x400000 -Wl,--disable-dynamicbase -o test_recorder.exe test_recorder.c
