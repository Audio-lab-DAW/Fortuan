#!/bin/bash
# Makes Fortuan-OS-MacBook.pkg: "Fortuan OS.app", for Intel and Apple Silicon, installed as root's own so that nothing else
# can exchange the disk program that later runs as administrator.
#   make_app.sh OUT-DIR VERSION        TRIAL=1: the build that takes pictures of its pages, never to be shipped
set -euo pipefail
OUT=$(mkdir -p "$1" && cd "$1" && pwd); VERSION=$2
cd "$(dirname "$0")"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
APP="$W/root/Fortuan OS.app"; mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
for arch in x86_64 arm64; do
  swift build -c release --arch $arch ${TRIAL:+-Xswiftc -DTRIAL} --scratch-path "$W/$arch"
done
for p in FortuanOSSetup fortuan-os-disk; do
  lipo -create "$W/x86_64/x86_64-apple-macosx/release/$p" "$W/arm64/arm64-apple-macosx/release/$p" -output "$APP/Contents/MacOS/$p"
done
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
</dict></plist>
P
codesign --force --sign - "$APP/Contents/MacOS/fortuan-os-disk"
codesign --force --sign - "$APP"
codesign --verify --deep --strict "$APP"
if [ -n "${TRIAL:-}" ]; then ditto "$APP" "$OUT/Fortuan OS trial.app"; exit 0; fi
pkgbuild --analyze --root "$W/root" "$W/parts.plist" >/dev/null
/usr/libexec/PlistBuddy -c 'Set :0:BundleIsRelocatable false' "$W/parts.plist"
pkgbuild --quiet --root "$W/root" --install-location /Applications --ownership recommended --identifier com.fortuan.os.setup \
  --version "$VERSION" --component-plist "$W/parts.plist" "$W/app.pkg"
productbuild --quiet --package "$W/app.pkg" "$OUT/Fortuan-OS-MacBook.pkg"
ls -l "$OUT/Fortuan-OS-MacBook.pkg"
