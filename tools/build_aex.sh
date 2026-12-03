#!/usr/bin/env bash
# ChromaForge - build the After Effects plug-in (ChromaForge.aex) on Windows.
#
# Requirements: the Adobe After Effects SDK and an LLVM-MinGW toolchain.
# Both are picked up from _tools/ by default; override with AE_SDK / LLVM_MINGW.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

SDK="${AE_SDK:-$ROOT/_tools/AfterEffectsSDK-main/Examples}"
TOOLCHAIN="${LLVM_MINGW:-$ROOT/_tools/llvm-mingw-20261117-ucrt-x86_64}"

CLANG="$TOOLCHAIN/bin/clang.exe"
CLANGXX="$TOOLCHAIN/bin/clang++.exe"
WINDRES="$TOOLCHAIN/bin/llvm-windres.exe"
OBJDUMP="$TOOLCHAIN/bin/llvm-objdump.exe"

for f in "$CLANG" "$CLANGXX" "$WINDRES"; do
    if [ ! -x "$f" ]; then
        echo "error: missing toolchain binary: $f" >&2
        exit 1
    fi
done
if [ ! -f "$SDK/Headers/AE_Effect.h" ]; then
    echo "error: After Effects SDK headers not found at $SDK/Headers" >&2
    exit 1
fi
if [ ! -x "$SDK/Resources/PiPLtool.exe" ]; then
    echo "error: PiPLtool.exe not found at $SDK/Resources" >&2
    exit 1
fi

BUILD="$ROOT/build/plugin"
DIST="$ROOT/dist"
OBJ="$BUILD/obj"
mkdir -p "$BUILD" "$DIST" "$OBJ"

COMMON_FLAGS=(
    -std=c++17 -O2 -fno-strict-aliasing -DNDEBUG
    -DWIN32 -D_WINDOWS -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00
    -fms-extensions -Wno-pragma-pack
    -I"$SDK/Headers" -I"$SDK/Headers/SP" -I"$SDK/Util" -I"$ROOT/src" -I"$ROOT/src/core" -I"$ROOT/src/engine" -I"$ROOT/src/effects" -I"$ROOT/src/app" -I"$ROOT/src/tools" -I"$ROOT/src/plugin"
)

echo "== 1/4 PiPL =="
# Relative paths: PiPLtool.exe treats arguments starting with '/' as options.
"$CLANG" -E -P -x c -I"$SDK/Headers" -I"src/plugin" "src/plugin/ChromaForgePiPL.r" \
    -o "build/plugin/ChromaForgePiPL.rr"
"$SDK/Resources/PiPLtool.exe" "build/plugin/ChromaForgePiPL.rr" "build/plugin/ChromaForgePiPL.rc"

echo "== 2/4 resources =="
"$WINDRES" -I"$SDK/Headers" "$BUILD/ChromaForgePiPL.rc" -o "$OBJ/pipl.res"
"$WINDRES" "$ROOT/src/plugin/ChromaForge.rc" -o "$OBJ/version.res"
# Tile pictures are drawn procedurally at runtime (src/app/EffectThumb.cpp), so
# there are no picture resources to embed.

echo "== 3/4 objects =="
SOURCES=(
    src/app/AppCore.cpp
    src/app/AppInput.cpp
    src/app/AppPaint.cpp
    src/app/AppPaintParams.cpp
    src/app/ImageIO.cpp
    src/app/EffectThumb.cpp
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
    src/tools/PngWrite.cpp
    src/tools/TestImage.cpp
    src/plugin/AEBridge.cpp
    src/plugin/EditorHost.cpp
    src/plugin/ChromaForgePlugin.cpp
)

OBJS=()
for src in "${SOURCES[@]}"; do
    name="$(basename "$src" .cpp).o"
    echo "   $src"
    "$CLANGXX" "${COMMON_FLAGS[@]}" -c "$ROOT/$src" -o "$OBJ/$name"
    OBJS+=("$OBJ/$name")
done

echo "== 4/4 link =="
"$CLANGXX" -shared -static -static-libgcc \
    -o "$DIST/ChromaForge.aex" \
    "${OBJS[@]}" "$OBJ/pipl.res" "$OBJ/version.res" \
    -Wl,--no-insert-timestamp \
    -luser32 -lgdi32 -lcomdlg32 -lole32 -lshell32 -lwindowscodecs -luuid -lcomctl32 -loleaut32 -lgdiplus -lmsimg32 -lmsvcrt

echo "== verify =="
"$OBJDUMP" -p "$DIST/ChromaForge.aex" | grep -E "DLL Name|EffectMain" || true
"$OBJDUMP" -h "$DIST/ChromaForge.aex" | grep -i rsrc || true
ls -l "$DIST/ChromaForge.aex"
echo "OK: $DIST/ChromaForge.aex"
