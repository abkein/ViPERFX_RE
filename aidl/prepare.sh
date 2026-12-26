#!/usr/bin/env bash
# Generate the frozen platform interfaces and the app control interface separately.
set -euo pipefail
cd "$(dirname "$0")/.."
compiler="${ANDROID_HOME:?Set ANDROID_HOME}/build-tools/37.0.0/aidl"
work=build/aidl
mkdir -p "$work/api"

fetch() {
    local project=$1 module=$2 version=$3 hash=$4
    local dir="$work/api/$module"
    if [[ ! -f "$dir/.hash" ]]; then
        local url="https://android.googlesource.com/platform/${project%%:*}/+archive/refs/heads/android16-release"
        mkdir -p "$dir"
        curl -fsSL --retry 2 "$url/${project#*:}/aidl_api/$module/$version.tar.gz" | tar xz -C "$dir"
    fi
    if [[ $(tail -1 "$dir/.hash") != "$hash" ]]; then
        echo "Unexpected AIDL interface hash for $module v$version" >&2
        exit 1
    fi
    imports+=("-I$dir")
    dirs+=("$dir")
}

imports=()
dirs=()
fetch hardware/interfaces:audio/aidl android.hardware.audio.effect 3 bfeb16c941085370dc6b68bcd7aec2dbb9435f49
fetch hardware/interfaces:audio/aidl android.hardware.audio.common 4 0ee71d2de1a8f272238a96f6da793744e6dd3e60
fetch hardware/interfaces:common/aidl android.hardware.common 2 c32ddfdeb69c6e4a8a45519e6f9a39c4b66fd99f
fetch hardware/interfaces:common/fmq/aidl android.hardware.common.fmq 1 6a780550f6e6965d6969fd7964c3ca81b6b0ccdf
fetch system/hardware/interfaces:media android.media.audio.common.types 4 af71e6ae2c6861fc2b09bb477e7285e6777cd41c
fetch system/hardware/interfaces:media android.media.audio.eraser.types 1 d0f24b98624bc07be92c5dc38302f967c522ff14

flags=(--lang=ndk --structured --min_sdk_version=33 -o "$work/generated" -h "$work/generated/include")
for dir in "${dirs[@]}"; do
    options=()
    if [[ $dir == "$work/api/android.hardware.audio.effect" ]]; then
        options=(--version=3 --hash="$(tail -1 "$dir/.hash")")
    fi
    mapfile -t sources < <(find "$dir" -name '*.aidl' | LC_ALL=C sort)
    "$compiler" "${flags[@]}" --stability=vintf "${options[@]}" "${imports[@]}" "${sources[@]}"
done
"$compiler" "${flags[@]}" -Iaidl aidl/viper/fx/IViperControl.aidl
