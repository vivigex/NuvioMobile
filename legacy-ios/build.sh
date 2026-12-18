#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

source_dir="$(cd "$(dirname "$0")" && pwd)"
output_dir="${1:-$source_dir/build}"
mkdir -p "$output_dir"
output_dir="$(cd "$output_dir" && pwd)"
staging="$(mktemp -d)"
trap 'rm -rf "$staging"' EXIT
app="$staging/Payload/NuvioLegacy.app"
mkdir -p "$app"
sdk="$(xcrun --sdk iphoneos --show-sdk-path)"

xcrun --sdk iphoneos clang -target arm64-apple-ios12.0 -isysroot "$sdk" \
    -fobjc-arc -O2 -Werror=unguarded-availability -Werror=unguarded-availability-new \
    -Wl,-no_fixup_chains -framework UIKit -framework Foundation -framework AVKit \
    -framework AVFoundation "$source_dir/main.m" -o "$app/NuvioLegacy"
xcrun --sdk iphoneos ibtool --compile "$app/LaunchScreen.storyboardc" \
    --minimum-deployment-target 12.0 --target-device ipad "$source_dir/LaunchScreen.storyboard"
cp "$source_dir/Info.plist" "$app/Info.plist"
plutil -lint "$app/Info.plist"

test "$(xcrun lipo -archs "$app/NuvioLegacy")" = arm64
test "$(plutil -extract MinimumOSVersion raw "$app/Info.plist")" = 12.0
xcrun vtool -show-build "$app/NuvioLegacy" | tee "$output_dir/deployment.txt"
grep -Eq '^[[:space:]]*(minos|version)[[:space:]]+12\.0([[:space:]]|$)' "$output_dir/deployment.txt"
rm -f "$output_dir/NuvioLegacy-unsigned.ipa"
(cd "$staging" && zip -q -r "$output_dir/NuvioLegacy-unsigned.ipa" Payload)
