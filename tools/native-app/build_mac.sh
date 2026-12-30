#!/usr/bin/env bash
# task NUI stage 3: build "Fortuan Native.app" for Apple Silicon and Intel and join them into one universal app.
# FN_ARCHS=arm64: only build-arm64/, nothing joined.
#   tools/native-app/build_mac.sh <skia cache dir> <out dir>
# Leaves build-arm64/ and build-x64/ (the one of this machine's kind with the test programs of native-ui.yml's mac job: add a new one to TESTS) and <out>/Fortuan Native.app (ad hoc signed).
set -euo pipefail
# Ilja's own Mac mini (the self-hosted runner) is worked on while it builds: lowest priority and two jobs, never every core.
# It froze under a build with one job per core on 30 Dec 2026. FN_JOBS=n sets another number.
if [ "${RUNNER_ENVIRONMENT:-}" = self-hosted ] && [ -z "${FN_GENTLE:-}" ]; then
  export FN_GENTLE=1 FN_JOBS="${FN_JOBS:-2}" CARGO_BUILD_JOBS="${CARGO_BUILD_JOBS:-2}"
  exec nice -n 19 taskpolicy -b bash "$0" "$@"
fi
CACHE="$1"; OUT="$2"
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
TESTS="headless arrange_test plugins_test mixer_test pianoroll_test files_test play_test update_test crash_test"  # only what the Mac job runs: every program is big, and Linux and Windows build them all
HOST=$([ "$(uname -m)" = arm64 ] && echo arm64 || echo x64)   # the test programs are built for the machine they run on
J=${FN_JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}
for A in ${FN_ARCHS:-arm64 x64}; do
  SK=$("$HERE/tools/native-app/fetch_skia.sh" "macos-Release-$A" "$CACHE")
  ARCH=$([ "$A" = x64 ] && echo x86_64 || echo arm64)
  # stage 13: VST3_SDK_ROOT set = the linked 421Thalamus hosts VST3 plug-ins
  VST=(); [ -n "${VST3_SDK_ROOT:-}" ] && VST=(-DVST3_SDK_ROOT="$VST3_SDK_ROOT" -DAL_SDK_EXAMPLES=OFF)
  cmake -S "$HERE/native/app" -B "build-$A" -DSKIA_DIR="$SK" -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DCMAKE_BUILD_TYPE=Release ${VST[@]+"${VST[@]}"} > "cmake-$A.txt" 2>&1 \
    || { tail -40 "cmake-$A.txt"; exit 1; }
  T=(fortuan_native); [ "$A" = "$HOST" ] && for t in $TESTS; do T+=("fortuan_native_$t"); done
  cmake --build "build-$A" -j "$J" --target "${T[@]}" > "build-$A.txt" 2>&1 || { grep -E 'error|Undefined|ld:' "build-$A.txt" | head -60; tail -20 "build-$A.txt"; exit 1; }
done
[ "${FN_ARCHS:-}" = arm64 ] && exit 0   # a check on Apple Silicon only: no app is joined
mkdir -p "$OUT"; rm -rf "$OUT/Fortuan Native.app"
cp -R "build-arm64/Fortuan Native.app" "$OUT/"
BIN="$OUT/Fortuan Native.app/Contents/MacOS/Fortuan Native"
lipo -create "build-arm64/Fortuan Native.app/Contents/MacOS/Fortuan Native" "build-x64/Fortuan Native.app/Contents/MacOS/Fortuan Native" -output "$BIN"
lipo -info "$BIN"
# Vocal's real singers: the program beside the app, joined the same way and signed before the bundle that holds it
S="Contents/MacOS/fortuan-singer"
lipo -create "build-arm64/Fortuan Native.app/$S" "build-x64/Fortuan Native.app/$S" -output "$OUT/Fortuan Native.app/$S"
lipo -info "$OUT/Fortuan Native.app/$S"
lipo -info "$OUT/Fortuan Native.app/$S" | grep x86_64 | grep -q arm64
codesign --force --sign - "$OUT/Fortuan Native.app/$S"
codesign --force --deep --sign - "$OUT/Fortuan Native.app"
codesign --verify --deep --strict "$OUT/Fortuan Native.app" && echo "signature valid (ad hoc)"
