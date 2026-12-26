# AIDL driver with Dynamic EQ

This directory contains the adapted [Lipton4FX wrapper](https://github.com/lipton793/Lipton4FX-Driver/tree/d1d5a93c8028391a3d1c900d98da2cca8cdeb309/src/aidl)
by Lipton793 and Peridot Dev. It uses this repository’s parameter decoder and
the ViPERDSP submodule. The build needs no separate Lipton checkout or patch
application. The upstream DSP notices still apply.

## Build from the repository root

Use Linux x86-64, GNU Make, Bash, Python 3.9+, CMake 3.22+, curl, tar, zip,
unzip, GNU binutils and coreutils. The host tests also use a C and C++20
compiler. The Android build was tested with NDK r28c, SDK Build Tools 37.0.0
and platform 37.0 with `optional/libbinder_ndk_cpp`.

```sh
git submodule update --init --recursive
export ANDROID_HOME=/path/to/android-sdk
export ANDROID_NDK_HOME=/path/to/android-ndk-r28c
make aidl-test
make aidl-zip
```

The module and its SHA-256 checksum appear under `out/`. The default module
name is `ViPER4Android-RE-AIDL-v2.1.2-local-binder.2.zip`. It shares the
upstream AIDL module ID, so installing it replaces the previous module.
Keep a working backup and recovery method. Use only one variant at a time.

`make aidl-libs ABI=arm64-v8a` builds one library. Packaging always builds
both architectures. Use `JOBS=2` to reduce parallelism. Intermediate files
stay under `build/aidl/`.

## Inputs

- The DSP commit recorded in the submodule is the build input. The
  `dynamic-eq` tracking branch is used only for explicit remote updates.
- `aidl/layout.py` downloads two Kotlin parameter definitions from the
  [matching app](https://github.com/abkein/ViPER4Android/tree/721cc4fdf59dd67b605baa9db83e018dbd419971)
  and checks their SHA-256 hashes. Pass `APP_DIR=../ViPER4Android` to use
  a local app checkout. Both Android builds and the host tests compile
  assertions for 187 layout constants and 135 parameter IDs.
- `make aidl-prepare` fetches the frozen Android 16 AIDL definitions, checks
  the interface version hashes and generates NDK bindings for effect HAL v3.
  The wrapper accepts stereo float PCM.
- The package target verifies the [upstream AIDL v2.1.2 archive](https://github.com/likelikeslike/ViPERFX_RE/releases/tag/v2.1.2)
  by SHA-256. It reuses the installer and policy files, adjusts service
  detection, removes the stock update URL and includes the locally compiled
  libraries. Pass `AIDL_BASE_ZIP=/path/to/ViPER4Android-RE-AIDL-v2.1.2.zip`
  to use an existing archive. The default downloads are cached in the build tree.

## Control and audio paths

`viper.control` is an ordinary Binder service. Only the HAL effect binder
uses VINTF stability. The app sends a 12-byte typed header followed by either
a 1,156-byte legacy snapshot or a 1,276-byte snapshot with ten detector records.
ViPERDSP restores unity for the two output gains omitted by the Android app.
Indexed integer edits use `0x102A9` for mode, `0x102AA` for the lower cutoff
and `0x102AB` for the upper cutoff. The service replays settings for new sessions.

The status queue and its event word survive buffer-size changes. Reopening
replaces the input and output queues together. Android uses the platform
ashmem API. Linux tests use memfd and simulated Binder types.

The r2 adapter was tested on a Pixel 10 Pro XL running Android 17. Keep
the framework’s Binder close path and the local worker cleanup separate.
An earlier attempt to call `close()` directly on a vendor effect proxy
dispatched to the wrong method and crashed the HAL.

Host tests cover service registration retries, snapshot replacement, live
edits, DSP response, 10,000 queue transfers and 63 buffer resizes. Device
validation also requires checking `viper.control`, the reported version and
the processed-frame counter while playing audio.
