#!/usr/bin/env bash
# ChromaForge - build the plug-in ABI test (build/cf_plugin_test.exe).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

SDK="${AE_SDK:-$ROOT/_tools/AfterEffectsSDK-main/Examples}"
TOOLCHAIN="${LLVM_MINGW:-$ROOT/_tools/llvm-mingw-20261117-ucrt-x86_64}"
CLANGXX="$TOOLCHAIN/bin/clang++.exe"
OBJ="$ROOT/build/plugintestobj"
mkdir -p "$OBJ" "$ROOT/build"

FLAGS=(
    -std=c++17 -O2 -fno-strict-aliasing -DNDEBUG
    -DWIN32 -D_WINDOWS -DUNICODE -D_UNICODE
    -fms-extensions -Wno-pragma-pack
    -I"$SDK/Headers" -I"$SDK/Headers/SP" -I"$SDK/Util"
    -I"$ROOT/src" -I"$ROOT/src/core" -I"$ROOT/src/engine" -I"$ROOT/src/effects"
    -I"$ROOT/src/plugin"
)

SOURCES=(
    src/plugin/AEBridge.cpp
    src/engine/Blend.cpp
    src/engine/EffectUtils.cpp
    src/engine/Json.cpp
    src/engine/Registry.cpp
    src/engine/RenderEngine.cpp
    src/engine/Serialization.cpp
    src/effects/color/ColorEffects.cpp
    src/effects/contrast/ContrastEffects.cpp
    src/effects/film/FilmEffects.cpp
    src/effects/light/LightEffects.cpp
    src/tools/plugin_test.cpp
)

OBJS=()
for src in "${SOURCES[@]}"; do
    name="$(basename "$src" .cpp).o"
    "$CLANGXX" "${FLAGS[@]}" -c "$ROOT/$src" -o "$OBJ/$name"
    OBJS+=("$OBJ/$name")
done

"$CLANGXX" -static -static-libgcc -o "$ROOT/build/cf_plugin_test.exe" "${OBJS[@]}" \
    -luser32 -lgdi32 -lshell32 -lole32

echo "OK: build/cf_plugin_test.exe"
