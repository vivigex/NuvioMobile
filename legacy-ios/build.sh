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

source "$source_dir/prepare-quickjs.sh"
cp "$quickjs_dir/LICENSE" "$app/QuickJS-LICENSE.txt"

xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/SubtitleCuesTest.m" -o "$staging/subtitle-cues-test"
"$staging/subtitle-cues-test"
echo "Subtitle cue tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/PlaybackStateTest.m" -o "$staging/playback-state-test"
"$staging/playback-state-test"
echo "Playback startup tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/PlaybackSegmentsTest.m" -o "$staging/playback-segments-test"
"$staging/playback-segments-test"
echo "Playback segment tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/ResumeHistoryTest.m" -o "$staging/resume-history-test"
"$staging/resume-history-test"
echo "Resume history tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/AccountRequestsTest.m" -o "$staging/account-requests-test"
"$staging/account-requests-test"
echo "Account request tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/WatchedSelectionTest.m" -o "$staging/watched-selection-test"
"$staging/watched-selection-test"
echo "Watched selection tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/PluginLanguagesTest.m" -o "$staging/plugin-languages-test"
"$staging/plugin-languages-test"
echo "Plugin language tests passed."
xcrun --sdk macosx clang -fobjc-arc -framework Foundation "$source_dir/TraktResumeTest.m" -o "$staging/trakt-resume-test"
"$staging/trakt-resume-test"
echo "Trakt resume tests passed."
xcrun --sdk macosx clang -O1 -fobjc-arc "${quickjs_flags[@]}" "$source_dir/PluginRuntimeTest.m" \
    "${quickjs_sources[@]}" -framework Foundation -o "$staging/plugin-runtime-test"
"$staging/plugin-runtime-test"
echo "Plugin runtime tests passed."

xcrun --sdk iphoneos clang -target arm64-apple-ios12.0 -isysroot "$sdk" \
    -fobjc-arc -O2 -Werror=unguarded-availability -Werror=unguarded-availability-new \
    -Wl,-no_fixup_chains -framework UIKit -framework Foundation -framework AVKit \
    -framework AVFoundation -framework CoreGraphics -framework CoreMedia -framework MediaPlayer \
    -framework Security -framework AuthenticationServices "${quickjs_flags[@]}" "$source_dir/main.m" \
    "${quickjs_sources[@]}" -o "$app/NuvioLegacy"
xcrun --sdk iphoneos ibtool --compile "$app/LaunchScreen.storyboardc" \
    --minimum-deployment-target 12.0 --target-device ipad "$source_dir/LaunchScreen.storyboard"
cp "$source_dir/Info.plist" "$app/Info.plist"
if [[ -n "${NUVIO_PUBLISHABLE_KEY:-}" ]]; then
    plutil -replace NuvioPublishableKey -string "$NUVIO_PUBLISHABLE_KEY" "$app/Info.plist"
fi
plutil -lint "$app/Info.plist"

test "$(xcrun lipo -archs "$app/NuvioLegacy")" = arm64
test "$(plutil -extract MinimumOSVersion raw "$app/Info.plist")" = 12.0
xcrun vtool -show-build "$app/NuvioLegacy" | tee "$output_dir/deployment.txt"
grep -Eq '^[[:space:]]*(minos|version)[[:space:]]+12\.0([[:space:]]|$)' "$output_dir/deployment.txt"
rm -f "$output_dir/NuvioLegacy-unsigned.ipa"
(cd "$staging" && zip -q -r "$output_dir/NuvioLegacy-unsigned.ipa" Payload)
