# ViPERFX_RE

A reverse-engineered, modernized port of ViPER4Android. The DSP has been re-implemented from a decompilation of the original `libv4a_fx.so`, with audio processed in float32, dead code removed, and dependencies refreshed.

### Dynamic EQ branch

Each Dynamic EQ band has a Broadband, Band-linked or Custom detector. Pair this
driver with the [matching Android app](https://github.com/abkein/ViPER4Android/tree/721cc4fdf59dd67b605baa9db83e018dbd419971).
Existing presets default to Broadband. The [example preset](https://github.com/abkein/ViPER4Android/blob/721cc4fdf59dd67b605baa9db83e018dbd419971/examples/dynamic-eq-9-15khz.json)
uses a 9–15 kHz detector to control a 6 kHz cut.

Run `git submodule update --init --recursive` after switching to this branch.
Use `make aidl-zip` for the AIDL module or `make zip` for legacy devices.
See [Building](#building) for prerequisites.

If you want ViPER on desktop instead of Android, see:

- [ViPER4Windows](https://github.com/likelikeslike/ViPER4Windows)
- [ViPER4Mac](https://github.com/likelikeslike/ViPER4Mac)

## Module Architecture

ViPERFX_RE ships as **two separate Magisk modules**, both built around the same DSP engine (`ViPERDSP`) but integrated through different Android audio HAL interfaces. They are not interchangeable: each module is designed for a specific generation of Android’s audio framework. Installing the wrong one may either do nothing or cause boot issues.

### Non-AIDL (Legacy) Module

The non-AIDL module uses the **classic Android audio effect plugin interface** (often informally referred to as the “HIDL-based” path due to its association with the older audio HAL stack).

- **Why it no longer works on Android 15+:** Google has migrated the audio effect framework from the legacy C-based plugin model to a stable AIDL HAL implementation. Devices launching with Android 15 no longer support loading `effect_handle_t` plugins, as the old framework path has been removed entirely. See [AIDL for HALs](https://source.android.com/docs/core/architecture/aidl/aidl-hals) for more details.

### AIDL Module

The AIDL module implements the **modern audio effect HAL** introduced in Android 13, which became the only officially supported audio effect path for devices launching with Android 15 and later.

### Which module should you install?

Run the following command:

```bash
adb shell ps -A | grep "audio.*aidl"
adb shell su -c 'service list | grep -i IFactory'
```

The following effects factory entry identifies an AIDL device. A Bluetooth AIDL service alone does not establish which effects HAL the device uses.

```shell
... android.hardware.audio.effect.IFactory/default: [android.hardware.audio.effect.IFactory]
```

## Disclaimers

- **Tested hardware is narrow.** Non-AIDL is confirmed on Pixel 8 Pro / Android 14. AIDL is confirmed on Pixel 8 Pro / Android 16. Other devices may bootloop, may need vendor-specific shims (e.g. ShadoV's [PIXAML](https://github.com/ShadoV90/PIXAML) for AIDL on some Pixels), or may simply do nothing. Make a backup before flashing.
- **Audio fidelity is best-effort.** The DSP is decompiled from `libv4a_fx.so`. Subtle deviations from the original ViPER4Android are expected. If you spot one, please open a PR — the source is here precisely so it can be improved.
- **Not for commercial use.** This is a reverse-engineering project and may carry legal restrictions in your jurisdiction. Use at your own risk.

## Installation

1. [Build the module](#building) for your effects HAL and the matching Android app. The original upstream 2.1.2 binaries predate the detector controls.
2. Flash the Magisk module. **Do not flash both modules.**
3. Install the app.
4. Reboot. Open the app and verify effects are applied (use any of the diagnostic commands below to confirm).

### Self-mounting behavior

Under KernelSU and APatch, both modules ship `skip_mount` and `skip_mountify`, so the manager or metamodule does not mount their `system` trees. Each module instead bind-mounts its driver libraries and patched audio-effect configuration from its own module directory during `service.sh`. Under Magisk, the markers are removed and Magisk mounts the module tree normally.

This behavior is compatible with Magisk, KernelSU, APatch, Hybrid Mount, Magic Mount RS, Magic Mount, meta-overlayfs, and Mountify.

## Troubleshooting

> [!NOTE]
> Both modules mount the driver `.so` and the `audio_effects*.xml` config into `/vendor` (and `/system` where present). This is verified with **MagiskSU** and **KernelSU Next**. The AIDL module is confirmed not compatible with **AudioModificationLibrary**, so disable it if you want to use AIDL module.

> [!IMPORTANT]
> When opening an issue, capture the relevant logs _while reproducing the problem_ and attach them. The commands below are listed in the order you should run them when troubleshooting. Run the section that matches your module.

### Log Tags

The driver and DSP log under **`ViPER`**. The app uses **`ViPER4Android`**. The `AHAL_*` tags come from the AOSP AIDL effect framework and appear only on the AIDL path.

| Tag                  | Module    | Level   |
| -------------------- | --------- | ------- |
| `ViPER`              | both      | D/I/E   |
| `AHAL_EffectImpl`    | AIDL only | D/I/V/E |
| `AHAL_EffectContext` | AIDL only | E       |
| `AHAL_EffectThread`  | AIDL only | V       |

### Non-AIDL (Legacy)

The non-AIDL driver is `libv4a_re.so`. It receives parameters over the classic `effect_param_t` command interface.

#### 1. Check if the driver is loaded

```bash
adb logcat -d -s 'ViPER:*' | grep -E 'Welcome|version|created'
```

Expected (the version line must match the module you flashed):

```bash
ViPER: Welcome to ViPER FX
ViPER: Current version is ...
ViPER: ViperContext created
```

If missing, the audio framework never loaded the `.so`. Verify the config was patched (`audio_effects.xml` under `/vendor/etc` and/or `/system/etc`):

```bash
adb shell su -c 'grep -r v4a /vendor/etc /system/etc 2>/dev/null'
```

Expected:

```bash
/vendor/etc/audio_effects.xml:        <library name="v4a_re" path="libv4a_re.so"/>
/vendor/etc/audio_effects.xml:        <effect name="v4a_standard_re" library="v4a_re" uuid="90380da3-8536-4744-a6a3-5731970e640f"/>
/system/etc/audio_effects.xml:        <library name="v4a_re" path="libv4a_re.so"/>
/system/etc/audio_effects.xml:        <effect name="v4a_standard_re" library="v4a_re" uuid="90380da3-8536-4744-a6a3-5731970e640f"/>
```

Then verify the SELinux label on the library itself:

```bash
adb shell su -c 'ls -Z /vendor/lib*/soundfx/libv4a_re.so'
```

Expected:

```bash
u:object_r:vendor_file:s0 /vendor/lib/soundfx/libv4a_re.so
u:object_r:vendor_file:s0 /vendor/lib64/soundfx/libv4a_re.so
```

#### 2. Dump the audioserver effect list

```bash
adb shell su -c 'dumpsys media.audio_flinger | grep -E -A5 -B7 "90380da3"'
```

Expected:

```bash
1 effects for session 0
    In buffer                         Out buffer                           Active tracks:
    0xb40000718d612da0 -> 0x72579a1000   0x72579a1000 -> 0xb40000718d612da0   0
    Effect ID 11:
        Session State Registered Internal Enabled Suspended:
        00000   002   y          n        y       n
        Descriptor:
        - UUID: 90380da3-8536-4744-a6a3-5731970e640f
        - TYPE: ec7178ec-e5e1-4432-a3f4-4657e6795210
        - apiVersion: 00000000
        - flags: 00005010 (conn. mode: insert, insert pref: last, volume mgmt: none, input mode: direct, output mode: direct)
        - name: ViPERDSP
        - implementor: viper.WYF, Martmists, Iscle, llsl
```

#### 3. Check SELinux denials

```bash
adb logcat -d -s audit | grep v4a
# or, broader:
adb logcat -d | grep -E 'avc.*denied.*(v4a|soundfx)'
```

If you see `avc: denied` lines naming the audio process and the driver `.so`, the live policy injection from `post-fs-data.sh` did not stick. This is the single most common cause of "module installs cleanly but audio is unprocessed." The legacy effect runs inside `audioserver` (or the legacy audio HAL), not the AIDL service.

### AIDL

The AIDL driver is `libv4a_aidl.so`. It publishes a binder service, **`viper.control`**, when the audio HAL loads it, the app sends all parameters, DDC/convolver data, and status requests over that service.

#### 1. Check if the AIDL driver is loaded and the service is registered

```bash
adb logcat -d -s 'ViPER:*' | grep -E 'Welcome|version|addService|AIDL open|FMQ'
```

Check for successful service registration at startup and a successful open during playback. For example, the r2 build logs the following lines.

```bash
ViPER: Ctrl: v2.1.2-local-binder.2 addService viper.control -> 0 (weak=1 lookup=1)
ViPER: Welcome to ViPER FX
ViPER: Current version is v2.1.2-local-binder.2 (20261226)
ViPER: AIDL open: 48000 Hz, 960 frames, status 0
```

Confirm the service is published:

```bash
adb shell su -c 'service list | grep -i viper'
```

Expected:

```bash
... viper.control: [viper.fx.IViperControl]
```

If the service is missing, check the effect registration and library path.

```bash
adb shell su -c 'grep v4a /vendor/etc/audio_effects_config.xml'
```

Expected:

```bash
<library name="v4a_aidl" path="libv4a_aidl.so"/>
<effect name="v4a_standard_aidl" library="v4a_aidl" uuid="90380da3-8536-4744-a6a3-5731970e640f" type="7261676f-6d75-7369-6364-28e2fd3ac39e"/>
```

Then verify the SELinux label on the library itself:

```bash
adb shell su -c 'ls -Z /vendor/lib*/soundfx/libv4a_aidl.so'
```

Expected:

```bash
u:object_r:vendor_file:s0 /vendor/lib/soundfx/libv4a_aidl.so
u:object_r:vendor_file:s0 /vendor/lib64/soundfx/libv4a_aidl.so
```

#### 2. Dump the audioserver effect list

```bash
adb shell su -c 'dumpsys media.audio_flinger | grep -E -A5 -B7 "90380da3"'
```

Expected:

```bash
1 effects for session 0
    In buffer                               Out buffer                                 Active tracks:
    0xb40000778e915020 -> 0xb40000778e959220   0xb40000778e959220 -> 0xb40000778e915020   0
    Effect ID 1035:
        Session State Registered Internal Enabled Suspended:
        00000   003   y          n        y       n
        Descriptor:
        - UUID: 90380da3-8536-4744-a6a3-5731970e640f
        - TYPE: 7261676f-6d75-7369-6364-28e2fd3ac39e
        - name: ViPER4Android (Dynamic EQ)
        - implementor: Lipton793, Peridot Dev, viper.WYF, Martmists, Iscle, llsl
```

#### 3. Check the binder service SELinux declaration

The module provides a service label and rules for registration and lookup. The live mapping can depend on the root manager. Check service availability and access from the app as well as the file.

```bash
adb shell su -c 'grep -i viper /vendor/etc/selinux/vendor_service_contexts'
```

Expected:

```bash
viper.control    u:object_r:viper_control_service:s0
```

Check for denials while toggling the master switch or dragging a slider in the app:

```bash
adb logcat -d -s audit | grep -iE 'viper.control|service_manager'
# or, broader:
adb shell su -c 'dmesg | grep -iE "avc.*viper.control"'
```

Expected: **no output.** Common denials and what they mean:

- `denied { add } ... name=viper.control ... tclass=service_manager`: the HAL could not register the service
- `denied { find } ... name=viper.control scontext=u:r:untrusted_app ...`: the app could not look up the service

#### 4. Filter logcat by the audio HAL process

```bash
# Find the audio HAL process name (device-specific)
adb shell ps -A | grep audio
```

Expected (Pixel 8 Pro):

```bash
audioserver   ...  S android.hardware.audio.service-aidl.aoc
audioserver   ...  S audioserver
```

Then filter logcat by the HAL PID:

```bash
adb logcat --pid=$(adb shell pidof android.hardware.audio.service-aidl.aoc | tr -d '\r') -s 'ViPER:*' 'AHAL_EffectImpl:*'
```

**The HAL process name is device-specific.**

## Building

Initialize the pinned ViPERDSP submodule first. Set `ANDROID_NDK_HOME` to your NDK root.
Both builds use CMake and Make.

```bash
git submodule update --init --recursive
make aidl-test   # Linux host tests, no Android toolchain required
make aidl-libs   # libv4a_aidl.so for arm64-v8a and armeabi-v7a
make aidl-zip    # build both and package the AIDL module in out/
```

See [AIDL build and tests](aidl/README.md) for SDK requirements, inputs and compatibility.

For the legacy audio effect interface, use the existing targets.

```bash
make libs        # libv4a_re.so for arm64-v8a and armeabi-v7a
make zip         # build and package the legacy Magisk module
```

## Credits

- Zhuhang and ViPER520 — original ViPER4Android.
- Martmists, Iscle, llsl — reverse-engineering of the DSP.
- Lipton793 and Peridot Dev — [Lipton4FX AIDL adapter](https://github.com/lipton793/Lipton4FX-Driver/tree/d1d5a93c8028391a3d1c900d98da2cca8cdeb309/src/aidl), adapted for this branch.
