#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Sourced by the device build and the simulator test with their own staging directories.

quickjs_version=2026-06-04
quickjs_sha256=b376e839b322978313d929fd20663b11ba58b75df5a46c126dd19ea2fa70ad2a
quickjs_archive="$staging/quickjs.tar.xz"
curl --silent --show-error --fail --location --retry 2 --max-time 60 \
    "https://bellard.org/quickjs/quickjs-$quickjs_version.tar.xz" -o "$quickjs_archive"
printf '%s  %s\n' "$quickjs_sha256" "$quickjs_archive" | shasum -a 256 -c -
tar -xJf "$quickjs_archive" -C "$staging"
quickjs_dir="$staging/quickjs-$quickjs_version"
quickjs_flags=(-I "$quickjs_dir" -D_GNU_SOURCE "-DCONFIG_VERSION=\"$quickjs_version\"")
quickjs_sources=("$quickjs_dir/quickjs.c" "$quickjs_dir/dtoa.c" "$quickjs_dir/libregexp.c"
    "$quickjs_dir/libunicode.c" "$quickjs_dir/cutils.c")
