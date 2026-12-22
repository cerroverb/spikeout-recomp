#!/usr/bin/env bash
# The Mac download: one Spikeout.app for Apple silicon and Intel, from the two systems' own downloads
# (tools/package-release.sh), signed with the project's Developer ID and notarized by Apple.
#
#   tools/mac-universal.sh VERSION ARM64_ZIP X64_ZIP OUT
#     MAC_SIGN_IDENTITY: "Developer ID Application: ..." in the keychain; empty: signed for no one, as before 0.2.2
#     (macOS then asks the player to allow it by hand), and not notarized.
#     ASC_KEY_FILE, ASC_KEY_ID, ASC_ISSUER_ID: the App Store Connect key Apple's notary service is asked with.
#
# OUT gets spikeout-VERSION-macos.zip, and the same app as -macos-arm64.zip and -macos-x64.zip: the in-game update
# of 0.2.1 and older looks for those names (src/net/update_versions.cpp; the signatures name their file).
set -euo pipefail
version=$1 arm=$(cd "$(dirname "$2")" && pwd)/$(basename "$2") x64=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
mkdir -p "$4"; out=$(cd "$4" && pwd)
repo=$(cd "$(dirname "$0")/.." && pwd)
entitlements="$repo/assets/macos/entitlements.plist"
work=$(mktemp -d)
ditto -x -k "$arm" "$work/arm" && ditto -x -k "$x64" "$work/x64"
name="spikeout-$version-macos"
mv "$work/arm/spikeout-$version-macos-arm64" "$work/$name"
app="$work/$name/Spikeout.app"
program="$app/Contents/MacOS/spikeout"
lipo -create "$program" "$work/x64/spikeout-$version-macos-x64/Spikeout.app/Contents/MacOS/spikeout" -output "$work/both"
mv "$work/both" "$program" && chmod 755 "$program"
lipo "$program" -verify_arch arm64 x86_64
echo "one program: $(lipo -archs "$program"), $(($(stat -f %z "$program") / 1048576)) MB"

sign() { # FILE
    if [ -n "${MAC_SIGN_IDENTITY:-}" ]; then
        codesign --force --options runtime --timestamp --entitlements "$entitlements" --sign "$MAC_SIGN_IDENTITY" "$1"
    else
        codesign --force --options runtime --entitlements "$entitlements" --sign - "$1"
    fi
}

# The hardened runtime (Apple notarizes nothing without it) stops a program running code it makes itself, unless its
# entitlements say so: tried here with a small program signed the same, on each processor this Mac can run.
clang -O1 -arch arm64 -arch x86_64 -mmacosx-version-min=13.3 "$repo/tools/mac_jit_probe.c" -o "$work/probe"
sign "$work/probe"
arch -arm64 "$work/probe"
if arch -x86_64 /usr/bin/true 2>/dev/null; then arch -x86_64 "$work/probe"; else echo "::warning::no Rosetta here: Intel not tried"; fi

sed -i '' -e "s/^macOS 13.3 or later, for Macs with .*/macOS 13.3 or later, Apple silicon and Intel in one app./" \
    -e '/^or open it, then System Settings/d' -e '/^build: please report how it goes/d' "$work/$name/README.txt"
if [ -n "${MAC_SIGN_IDENTITY:-}" ]; then
    echo "Signed, and checked by Apple (notarized): open it as any app." >> "$work/$name/README.txt"
else
    echo "Not signed: the first time, open it, then System Settings > Privacy & Security > Open Anyway." >> "$work/$name/README.txt"
fi
sign "$app"
codesign --verify --strict --verbose=2 "$app"
codesign -d --entitlements - "$app"
"$program" --version
arch -x86_64 "$program" --version 2>/dev/null || echo "::warning::the Intel half's --version not run here"

if [ -n "${MAC_SIGN_IDENTITY:-}" ]; then
    ditto -c -k --keepParent "$app" "$work/notarize.zip"
    key=(--key "$ASC_KEY_FILE" --key-id "$ASC_KEY_ID" --issuer "$ASC_ISSUER_ID")
    xcrun notarytool submit "$work/notarize.zip" "${key[@]}" --wait --timeout 60m --output-format json | tee "$work/answer.json" || true
    echo
    status=$(plutil -extract status raw -o - "$work/answer.json" || true)
    if [ "$status" != "Accepted" ]; then
        id=$(plutil -extract id raw -o - "$work/answer.json" || true)
        [ -n "$id" ] && xcrun notarytool log "$id" "${key[@]}" || true
        echo "Apple didn't notarize it: ${status:-no answer}" >&2
        exit 1
    fi
    xcrun stapler staple "$app" # (Apple's answer kept in the app: it opens with no internet too)
    xcrun stapler validate "$app"
    spctl --assess --type execute --verbose=2 "$app" # (as a player's Mac will ask)
fi
(cd "$work" && ditto -c -k --keepParent "$name" "$out/$name.zip")
cp "$out/$name.zip" "$out/$name-arm64.zip"
cp "$out/$name.zip" "$out/$name-x64.zip"
rm -rf "$work"
ls -l "$out"
