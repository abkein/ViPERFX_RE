#!/usr/bin/env python3
"""Generate C++ layout assertions for the Kotlin settings sent over Binder."""
import argparse
import hashlib
from pathlib import Path
import re
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/aidl'
APP_COMMIT = '721cc4fdf59dd67b605baa9db83e018dbd419971'
APP_FILES = {
    'ViperParamsLayout.kt': '86809b83b25669f6c081c0359d25e42b66cc8f5f6df76121bca4fe1f676e49a8',
    'ViperParams.kt': 'e864a3681424322de3ce0fa8550fb2fea1baf2fa938769530aeed3e444d84dd9',
}
APP_PATH = 'app/src/main/java/com/llsl/viper4android/viper'


def die(message):
    raise SystemExit(message)


def pinned_sources():
    directory = WORK / 'app' / APP_COMMIT
    directory.mkdir(parents=True, exist_ok=True)
    for name, digest in APP_FILES.items():
        path = directory / name
        if path.exists():
            data = path.read_bytes()
        else:
            url = f'https://raw.githubusercontent.com/abkein/ViPER4Android/{APP_COMMIT}/{APP_PATH}/{name}'
            with urllib.request.urlopen(url, timeout=40) as response:
                data = response.read()
        if hashlib.sha256(data).hexdigest() != digest:
            die(f'Unexpected checksum for {name} at {APP_COMMIT}')
        if not path.exists():
            path.write_bytes(data)
    return directory


def generate(directory):
    header = ROOT / 'ViPERDSP/include/ViPERParams.h'
    layout = directory / 'ViperParamsLayout.kt'
    ids = layout.with_name('ViperParams.kt')
    for p in (header, layout, ids):
        if not p.is_file():
            die(f'Missing source file {p}')
    lines = ['// Generated from the selected Kotlin layout. Also checked in the NDK build.',
             '#include <cstddef>', '#include <tuple>', '#include "ViPERParams.h"']
    # The Android wire format omits the two floats that the DSP already accounts for.
    lines.extend(['static_assert(offsetof(viper::MasterLimiterParams, left_gain) == 12);',
                  'static_assert(offsetof(viper::MasterLimiterParams, right_gain) == 16);'])
    fields = {}
    root = 'ViPERParams'
    current = None
    size = None
    checks = 0
    for line in layout.read_text().splitlines():
        obj = re.fullmatch(r'\s*object (\w+)\s*\{\s*', line)
        if obj:
            name = obj[1]
            current = root if name == 'ViperParamsLayout' else name + 'Params'
            continue
        if 'const val' not in line:
            continue
        m = re.fullmatch(r'\s*const val (\w+)(?::\s*Int)?\s*=\s*(\d+)\s*', line)
        if not m or not current:
            die('Unsupported layout declaration ' + line)
        field, value = m[1].lower(), int(m[2])
        fields[current, field] = value
        typ = 'viper::' + current
        if field == 'size':
            expr = f'sizeof({typ})'
            if current == root:
                size = value
            if current in (root, 'MasterLimiterParams'):
                value += 8
        elif field.endswith('_len'):
            expr = f'std::tuple_size_v<decltype({typ}::{field[:-4]})>'
        else:
            expr = f'offsetof({typ}, {field})'
            if current == root and field != 'master_limiter':
                value += 8
        lines.append(f'static_assert({expr} == {value}, "{current}.{field} differs from APK");')
        checks += 1
    if not size or checks < 187:
        die('Incomplete Kotlin layout')
    legacy = fields[root, 'dynamic_eq'] + fields['DynamicEqParams', 'detectors']
    if (size, legacy) != (1276, 1156):
        die('Expected dynamic-eq layouts of 1276 and 1156 bytes')
    lines += [f'constexpr size_t kAppSnapshotSize = {size};',
              f'constexpr size_t kAppLegacySize = {legacy};']
    params = {name.lower(): (name, int(code, 16)) for name, code in
              re.findall(r'constexpr int kParam(\w+)\s*=\s*(0x[0-9a-fA-F]+)', header.read_text())}
    kotlin = re.findall(r'const val PARAM_(\w+)\s*=\s*(0x[0-9a-fA-F]+)', ids.read_text())
    if len(kotlin) < 135:
        die('Incomplete Kotlin parameter ID table')
    for key, code in kotlin:
        ident = key.lower().replace('_', '')
        if ident not in params or params[ident][1] != int(code, 16):
            die(f'Parameter ID mismatch for {key} ({code})')
        if not 0x10101 <= int(code, 16) <= 0x103ff:
            die(f'{key} is outside the adapter parameter range')
        lines.append(f'static_assert(viper::params::kParam{params[ident][0]} == {code});')
    print(f'Checking {checks} layout constants and {len(kotlin)} parameter IDs', flush=True)
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--app', type=Path, help='Use a local ViPER4Android checkout')
    args = parser.parse_args()
    directory = args.app / APP_PATH if args.app else pinned_sources()
    generated = generate(directory)
    WORK.mkdir(parents=True, exist_ok=True)
    output = WORK / 'Layout.inc'
    if not output.exists() or output.read_text() != generated:
        output.write_text(generated)


if __name__ == '__main__':
    main()
