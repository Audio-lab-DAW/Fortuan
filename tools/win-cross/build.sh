#!/usr/bin/env bash
# Compile Fortuan Native for Windows on Linux and zip it. Needs LLVM 20, CMake, Ninja, Rust and xwin 0.6.5.
# Usage: XWIN=<folder for Microsoft's SDK> LLVM=<LLVM bin folder> tools/win-cross/build.sh
# Fetching the SDK accepts Microsoft's licence (Ilja, 2 Jan 2027). The SDK is never put in an artifact.
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="$PWD/tools/win-cross/bin:$HOME/.cargo/bin:$PATH"
[ -d "$XWIN/sdk" ] || xwin --accept-license --cache-dir "$XWIN.cache" --sdk-version 10.0.22621 splat --output "$XWIN"
rustup target add x86_64-pc-windows-msvc
SK=$(bash tools/native-app/fetch_skia.sh windows-Release-x64 "$PWD/skia")
FD=$(bash tools/native-app/fetch_fonts.sh "$PWD/fonts-dl")
[ -d vst3sdk ] || git clone --quiet --depth 1 --branch v3.8.1_build_84 --recursive --shallow-submodules https://github.com/steinbergmedia/vst3sdk.git vst3sdk
# SMTG_CREATE_MODULE_INFO=OFF: that step runs a Windows program; DAWs then read the plug-in itself
cmake -S native/app -B build -G "Ninja Multi-Config" -DCMAKE_TOOLCHAIN_FILE="$PWD/tools/win-cross/toolchain.cmake" \
  -DSKIA_DIR="$SK" -DFN_FONT_DIR="$FD" -DVST3_SDK_ROOT="$PWD/vst3sdk" -DAL_SDK_EXAMPLES=OFF -DSMTG_CREATE_MODULE_INFO=OFF
for f in Inter-Regular Inter-SemiBold Inter-Bold JetBrainsMono-Regular; do
  grep -qF "fonts/$f.ttf" build/fn_resources.cpp || { echo "The app would miss its font $f"; exit 1; }
done
cmake --build build --config Release --target fortuan_native fortuan_native_update_test
R=build/Release
rm -rf pkg && mkdir -p "pkg/Fortuan Native"
cp "$R/Fortuan Native.exe" $R/{icudtl.dat,*-OFL.txt,fortuan-singer.exe} "pkg/Fortuan Native/"
cp -r $R/{bench,licences} "pkg/Fortuan Native/"
[ -d $R/daw-bridge ] && cp -r $R/daw-bridge "pkg/Fortuan Native/"
(cd pkg && 7z a -bd -tzip ../Fortuan-Native-windows-x64.zip "Fortuan Native" > /dev/null)
cp $R/fortuan_native_update_test.exe .
