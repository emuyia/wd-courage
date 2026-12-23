#!/bin/bash
version=1.0

out=$(cd "${1:?usage: make.sh <output folder>}" && pwd) || exit 1
zip="$out/wd-courage-v$version.zip"
[ -e "$zip" ] && { echo "already exists: $zip" >&2; exit 1; }

cd "$(dirname "$0")/.." || exit 1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

dll_dir="$tmp/Engine/Binaries/ThirdParty/OpenVR/OpenVRv1_0_10/Win64"
mkdir -p "$dll_dir" &&
    cp openvr_api.dll wd-courage.ini wd-courage-subtitles.txt "$dll_dir/" &&
    (cd "$tmp" && zip -qrX "$zip" .) &&
    echo "$zip"
