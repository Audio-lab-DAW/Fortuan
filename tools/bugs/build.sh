#!/usr/bin/env bash
# Builds checks of the app fast: with what the bug watch compiled last night (release app-pictures, compiled.tar.zst), so a
# fresh computer needs minutes instead of half an hour.   tools/bugs/build.sh [--asan] TARGET...   -> build/ or build-asan/
set -euo pipefail
cd "$(dirname "$0")/../.."
# SkASAN_DEFINED: Skia arrives compiled without the sanitizer, and its own sanitizer header would make its arrays 8 bytes bigger here than there.
DIR=build; MORE=(-DFN_ENGINE=OFF)
if [ "${1:-}" = --asan ]; then shift; DIR=build-asan; MORE+=("-DCMAKE_CXX_FLAGS=-fsanitize=address -fno-omit-frame-pointer -g1 -DSkASAN_DEFINED" "-DCMAKE_C_FLAGS=-fsanitize=address -g1"); fi
for t in ccache ninja zstd; do command -v $t; done > /dev/null || { sudo apt-get update -q; sudo apt-get install -y -q ninja-build libfontconfig1-dev fonts-dejavu-core ccache zstd; } > /dev/null
export CCACHE_DIR="${CCACHE_DIR:-$HOME/.cache/fortuan-ccache}" CCACHE_BASEDIR="$PWD" CCACHE_NOHASHDIR=1 CCACHE_MAXSIZE=3G CCACHE_SLOPPINESS=time_macros
export CCACHE_COMPILERCHECK=content
if [ ! -d "$CCACHE_DIR" ]; then
  mkdir -p "$CCACHE_DIR"
  curl -fsSL --retry 3 https://github.com/Fortuan421/Fortuan/releases/download/app-pictures/compiled.tar.zst | zstd -qdc | tar -C "$CCACHE_DIR" -xf - || echo "No compiled files to start from: this takes about half an hour"
fi
SK=$(tools/native-app/fetch_skia.sh linux-Release-x64 "$PWD/build-skia")
[ -f "$DIR/build.ninja" ] || cmake -S native/app -B "$DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSKIA_DIR="$SK" -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DCMAKE_C_COMPILER_LAUNCHER=ccache "${MORE[@]}" > /dev/null
cmake --build "$DIR" --target "$@" | tail -2
ccache -s | grep -iE "hits|misses" | head -2
