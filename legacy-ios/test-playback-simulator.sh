#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

source_dir="$(cd "$(dirname "$0")" && pwd)"
staging="$(mktemp -d)"
app="$staging/PlaybackSmokeTest.app"
bundle_id=org.nuviolegacy.playbacktest
mkdir -p "$app"
cp "$source_dir/../testFixtures/subtitles/video.mp4" "$app/video.mp4"
cat > "$app/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleExecutable</key><string>PlaybackSmokeTest</string>
    <key>CFBundleIdentifier</key><string>org.nuviolegacy.playbacktest</string>
    <key>CFBundleName</key><string>Playback Smoke Test</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>MinimumOSVersion</key><string>18.0</string>
    <key>UIDeviceFamily</key><array><integer>2</integer></array>
</dict>
</plist>
PLIST

sdk="$(xcrun --sdk iphonesimulator --show-sdk-path)"

source "$source_dir/prepare-quickjs.sh"

xcrun --sdk iphonesimulator clang -target "$(uname -m)-apple-ios18.0-simulator" -isysroot "$sdk" \
    -fobjc-arc -O1 -framework UIKit -framework Foundation -framework AVKit \
    -framework AVFoundation -framework CoreGraphics -framework CoreMedia -framework MediaPlayer \
    -framework Security -framework AuthenticationServices "${quickjs_flags[@]}" "$source_dir/PlaybackSmokeTest.m" \
    "${quickjs_sources[@]}" -o "$app/PlaybackSmokeTest"
codesign --force --sign - "$app"

device="$(xcrun simctl list devices available --json | python3 -c '
import json
import sys

devices = json.load(sys.stdin)["devices"]
for runtime in sorted(devices, reverse=True):
    if not runtime.startswith("com.apple.CoreSimulator.SimRuntime.iOS-18-"):
        continue
    for candidate in devices[runtime]:
        if candidate["name"].startswith("iPad") and candidate["isAvailable"]:
            print(candidate["udid"])
            sys.exit(0)
sys.exit("No available iPad simulator with an iOS 18 runtime")
')"
xcrun simctl bootstatus "$device" -b
xcrun simctl install "$device" "$app"
container="$(xcrun simctl get_app_container "$device" "$bundle_id" data)"
result="$container/Documents/playback-result.txt"
for mode in startup-profile cloud-load cloud-source-cache recommended-sources fresh seconds percent sources-hls hls-fresh hls-seconds; do
    if [[ -f "$result" ]]; then mv "$result" "$staging/previous-result.txt"; fi
    xcrun simctl launch "$device" "$bundle_id" "$mode"
    for attempt in {1..45}; do
        if [[ -f "$result" ]]; then break; fi
        sleep 1
    done
    if [[ ! -f "$result" ]]; then
        echo "Playback test timed out ($mode)" >&2
        exit 1
    fi
    cat "$result"
    grep -q '^PASS ' "$result"
    xcrun simctl terminate "$device" "$bundle_id"
done
