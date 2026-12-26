#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOLCHAIN="${LLVM_MINGW:-$ROOT/_tools/llvm-mingw-20261117-ucrt-x86_64}"
mkdir -p "$ROOT/dist"
"$TOOLCHAIN/bin/clang++.exe" -std=c++17 -O2 -static -static-libgcc -DUNICODE -D_UNICODE -municode -mwindows \
  "$ROOT/src/sora/SoraPlugins.cpp" "$ROOT/src/engine/Json.cpp" -o "$ROOT/dist/SoraPlugins.exe" \
  -lwinhttp -lbcrypt -lversion -lshell32 -ladvapi32 -luser32 -lole32 -luuid
