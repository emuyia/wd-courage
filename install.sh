#!/bin/bash
repo=$(cd "$(dirname "$0")" && pwd)

remove=no
if [ "$1" = --remove ]; then
    remove=yes
    shift
fi

game=${1:-/mnt/1TB/SteamLibrary/steamapps/common/White Day VR Courage Test}
dir="$game/Engine/Binaries/ThirdParty/OpenVR/OpenVRv1_0_10/Win64"
dll="$dir/openvr_api.dll"
original="$dir/openvr_api.original.dll"

fail() {
    echo "$*" >&2
    exit 1
}

is_mod() { grep -qa 'wd-courage, VR_InitInternal' "$1"; }

merge_settings() {
    awk -F= -v old="$1" '
        BEGIN {
            while ((getline line < old) > 0) {
                sub(/\r$/, "", line)
                if (line !~ /^[A-Za-z]+=/) continue
                key = line
                sub(/=.*/, "", key)
                chosen[key] = substr(line, length(key) + 2)
            }
        }
        /^[A-Za-z]+=/ && ($1 in chosen) { print $1 "=" chosen[$1]; next }
        { print }
    ' "$2"
}

[ -f "$dll" ] || fail "openvr_api.dll not found under: $game"

if [ $remove = yes ]; then
    [ -f "$original" ] || fail "no backup"
    mv -f "$original" "$dll" || exit 1
    rm -f "$dir/wd-courage.ini" "$dir/wd-courage-subtitles.txt" "$dir/wd-courage.log"
    echo "removed, original restored"
    exit
fi

[ -f "$repo/openvr_api.dll" ] || fail "run ./build.sh first"
is_mod "$dll" || cp -p "$dll" "$original" || exit 1

if [ -f "$dir/wd-courage.ini" ]; then
    settings=$(merge_settings "$dir/wd-courage.ini" "$repo/wd-courage.ini") && printf '%s\n' "$settings" > "$dir/wd-courage.ini"
else
    cp "$repo/wd-courage.ini" "$dir/"
fi
cp "$repo/openvr_api.dll" "$repo/wd-courage-subtitles.txt" "$dir/" || exit 1
echo "installed"
