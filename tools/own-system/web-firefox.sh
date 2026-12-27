#!/bin/bash
# Fetches Firefox as Mozilla publishes it for Debian and Ubuntu, unchanged and always the newest: web-firefox.sh <file.deb>
# Mozilla lets its own build be passed on only like that (free, unchanged, the newest version), so it is not pinned as
# everything else here is. What is fetched is checked down the whole way: Mozilla's key by its fingerprint, the list by
# that key, the package by the list.
set -euo pipefail
OUT=${1:?where to}; AT=https://packages.mozilla.org/apt
KEY=35BAA0B33E9EB396F59CA838C0BA5CE6DC6315A3   # support.mozilla.org, "Install Firefox on Linux"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; export GNUPGHOME=$T/gpg; mkdir -m700 "$GNUPGHOME"
get() { curl -fsSL --retry 4 --retry-all-errors --max-time 300 "$1" -o "$2"; }
get $AT/repo-signing-key.gpg "$T/key"
gpg --quiet --batch --import "$T/key" 2>/dev/null
[ "$(gpg --batch --with-colons --fingerprint | awk -F: '$1 == "fpr" { print $10; exit }')" = $KEY ] || { echo "this is not Mozilla's key"; exit 1; }
gpg --batch --export $KEY > "$T/ring"
get $AT/dists/mozilla/InRelease "$T/InRelease"
gpgv --quiet --keyring "$T/ring" --output "$T/Release" "$T/InRelease" 2>/dev/null || { echo "Mozilla's list is not signed with its key"; exit 1; }
sum=$(awk '/^SHA256:/ { on = 1; next } /^[^ ]/ { on = 0 } on && $3 == "main/binary-amd64/Packages" { print $1 }' "$T/Release")
get $AT/dists/mozilla/main/binary-amd64/Packages "$T/Packages"
echo "$sum  $T/Packages" | sha256sum -c --quiet -
awk -v RS= '$0 ~ /(^|\n)Package: firefox\n/ { print; print "" }' "$T/Packages" | awk '/^Version:/ { v = $2 } /^Filename:/ { f = $2 } /^SHA256:/ { s = $2 } /^$/ { if (v && f && s) print v, f, s; v = f = s = "" }' | sort -V | tail -1 > "$T/newest"
read -r version file sha < "$T/newest"
get "$AT/$file" "$OUT"
echo "$sha  $OUT" | sha256sum -c --quiet -
echo "Firefox $version"
