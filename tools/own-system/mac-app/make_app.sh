#!/bin/bash
# Makes Fortuan-OS-MacBook.pkg: "Fortuan OS.app" and, in /Library/Application Support/Fortuan OS, the disk program. That one
# runs as administrator, and /Applications can be changed by other programs; the folder in /Library only by root.
#   make_app.sh OUT-DIR VERSION        TRIAL=1: the build that takes pictures of its pages, never to be shipped
set -euo pipefail
OUT=$(mkdir -p "$1" && cd "$1" && pwd); VERSION=$2
cd "$(dirname "$0")"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
APP="$W/root/Applications/Fortuan OS.app"; TOOL="$W/root/Library/Application Support/Fortuan OS/fortuan-os-disk"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$(dirname "$TOOL")"
for arch in x86_64 arm64; do
  swift build -c release --arch $arch ${TRIAL:+-Xswiftc -DTRIAL} --scratch-path "$W/$arch"
done
both() { lipo -create "$W/x86_64/x86_64-apple-macosx/release/$1" "$W/arm64/arm64-apple-macosx/release/$1" -output "$2"; }
both FortuanOSSetup "$APP/Contents/MacOS/FortuanOSSetup"; both fortuan-os-disk "$TOOL"
cp ../../../native/app/res/icon/icon.icns "$APP/Contents/Resources/fortuan.icns"
cat > "$APP/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.fortuan.os.setup</string>
<key>CFBundleName</key><string>Fortuan OS</string>
<key>CFBundleExecutable</key><string>FortuanOSSetup</string>
<key>CFBundleIconFile</key><string>fortuan</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$VERSION</string>
<key>CFBundleVersion</key><string>$VERSION</string>
<key>LSMinimumSystemVersion</key><string>12.0</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSRemovableVolumesUsageDescription</key><string>Fortuan OS writes itself onto the USB stick or disk you choose.</string>
</dict></plist>
P
codesign --force --sign - --identifier com.fortuan.os.disk "$TOOL"
codesign --force --sign - "$APP"
codesign --verify --deep --strict "$APP"
if [ -n "${TRIAL:-}" ]; then ditto "$APP" "$OUT/Fortuan OS trial.app"; exit 0; fi
pkgbuild --analyze --root "$W/root" "$W/parts.plist" >/dev/null
/usr/libexec/PlistBuddy -c 'Set :0:BundleIsRelocatable false' "$W/parts.plist"
pkgbuild --quiet --root "$W/root" --install-location / --ownership recommended --identifier com.fortuan.os.setup \
  --version "$VERSION" --component-plist "$W/parts.plist" --scripts pkg/scripts "$W/app.pkg"
sed "s/@VERSION@/$VERSION/" pkg/distribution.xml > "$W/distribution.xml"
productbuild --quiet --distribution "$W/distribution.xml" --resources pkg/resources --package-path "$W" "$OUT/Fortuan-OS-MacBook.pkg"
ls -l "$OUT/Fortuan-OS-MacBook.pkg"
