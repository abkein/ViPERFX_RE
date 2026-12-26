#!/usr/bin/env bash
# Keep the simulated Binder types and Android logging out of the NDK build.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
host=$root/aidl/tests
build=$root/build/aidl/host
mkdir -p "$build"
export TMPDIR="$build"
export CXX=${CXX:-c++}
flags=(-include cstdint -include cstring -include cmath -I"$root/build/aidl" -I"$root/ViPERDSP" -I"$root/ViPERDSP/include" -I"$root/aidl" -O1)

"$CXX" -std=c++20 "${flags[@]}" "$host/layout.cpp" -o "$build/layout"
"$build/layout"
"$CXX" -std=c++20 -O2 -pthread -Iaidl "$host/queue.cpp" -o "$build/queue"
timeout 20 "$build/queue"
echo "Queue test passed (10000 transfers)."

# Compile the same DSP sources as the driver with the native toolchain.
cd ViPERDSP
tmp=$(mktemp -d "$build/objects.XXXXXX")
trap 'rm -r -- "$tmp"' EXIT
export tmp
"${CC:-cc}" -O2 -c viper/utils/pffft.c -o "$tmp/fft.o"
find viper -name '*.cpp' -print0 | xargs -0 -P "${JOBS:-4}" -n1 bash -c '
    "$CXX" -std=c++17 -include cstdint -include cstring -include cmath -I. -Iinclude -O1 -c "$1" -o "$tmp/${1//\//_}.o"
' _
ar rcs "$tmp/libViPER.a" "$tmp/"*.o
"$CXX" -std=c++17 "${flags[@]}" tests/DynamicEQTest.cpp "$tmp/libViPER.a" -o "$build/eq"
"$build/eq"

cd "$root"
"$CXX" -std=c++20 "${flags[@]}" -Isrc/include -Isrc -c src/ViperContext.cpp -o "$tmp/context.o"
"$CXX" -std=c++20 "${flags[@]}" -I"$host" "$host/replay.cpp" \
    "$tmp/context.o" "$tmp/libViPER.a" -pthread -ldl -o "$build/replay"
"$build/replay"
"$CXX" -std=c++20 "${flags[@]}" "$host/stream.cpp" "$tmp/libViPER.a" -pthread -o "$build/stream"
timeout 20 "$build/stream"
