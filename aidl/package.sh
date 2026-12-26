#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
version=${1:?Missing AIDL version}
code=${2:?Missing AIDL version code}
name=ViPER4Android-RE-AIDL-v2.1.2.zip
archive=${3:-build/aidl/$name}
mkdir -p build/aidl out
stage=$(mktemp -d "$PWD/build/aidl/package.XXXXXX")
trap 'rm -r -- "$stage"' EXIT

# Retain the tested installer and policy files. Only extract after verifying the archive.
digest=2f3393663894b58b8f9e6d8895922eb9c2607745541588546ce0354317020a35
if [[ -z ${3:-} && ! -f $archive ]]; then
    curl -fsSL --retry 2 "https://github.com/likelikeslike/ViPERFX_RE/releases/download/v2.1.2/$name" -o "$stage/$name"
    echo "$digest  $stage/$name" | sha256sum -c -
    mv "$stage/$name" "$archive"
fi
echo "$digest  $archive" | sha256sum -c -
mkdir "$stage/module"
unzip -q "$archive" -x 'common/files/*.so' -d "$stage/module"
module=$stage/module
for abi in arm64-v8a armeabi-v7a; do
    lib="out/libv4a_aidl_$abi.so"
    for symbol in createEffect destroyEffect queryEffect; do
        nm -D --defined-only "$lib" | grep -E " T $symbol$"
    done
    nm -C "build/aidl/$abi/libv4a_aidl.so" | grep -E ' t ViPER::(Process|DispatchParamValue)\('
    strings "$lib" | grep -Fx 'viper.control'
    strings "$lib" | grep -Fx "$version"
    cp "$lib" "$module/common/files/"
done
sed -i -e 's/^name=.*/name=ViPER local (Lipton4FX AIDL adapter)/' \
    -e "s/^version=.*/version=$version/" \
    -e "s/^versionCode=.*/versionCode=$code/" \
    -e 's/^author=/author=Local build with wrapper by Lipton793 and Peridot Dev | original authors: /' \
    -e 's/^description=.*/description=Local ViPERDSP with Lipton4FX adapter for Android 15+ AIDL audio HAL (experimental)/' \
    -e '/^updateJson=/d' "$module/module.prop"
sed -i 's/ViPER4Android RE (AIDL) Installer/ViPER local (Dynamic EQ) AIDL/' "$module/customize.sh"
sed -i '/^if ! service list .*IFactory.*; then$/,/^fi$/{
    /^if ! service list /r aidl/detect-hal.sh
    d
}' "$module/customize.sh"
grep -q '^factory=android.hardware.audio.effect.IFactory/default$' "$module/customize.sh"
sed -i "s@if service list 2>/dev/null .*; then@if /system/bin/service check viper.control 2>/dev/null | grep -Fq 'Service viper.control: found'; then@" "$module/service.sh"
sh -n "$module/customize.sh"
sh -n "$module/service.sh"
output="ViPER4Android-RE-AIDL-$version.zip"
(cd "$module" && zip -qr "$stage/$output" .)
unzip -tq "$stage/$output"
mv "$stage/$output" "out/$output"
(cd out && sha256sum "$output" > "$output.sha256")
echo "Module: out/$output"
