#!/usr/bin/env python3
"""Check the game NRO that Actions will actually publish."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zipfile


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def verify_nro(data):
    require(data[16:20] == b'NRO0', 'Invalid NRO header')
    aset, = struct.unpack_from('<I', data, 0x18)
    require(data[aset:aset+4] == b'ASET', 'No NRO assets')
    offset, size = struct.unpack_from('<QQ', data, aset + 24)
    nacp = data[aset+offset:aset+offset+size]
    require(len(nacp) == size and size >= 0x3030, 'Invalid NACP')
    languages, = struct.unpack_from('<I', nacp, 0x302c)
    require(languages & 0xffff, 'No supported languages')
    for i in range(16):
        slot = nacp[i*768:(i+1)*768]
        name = slot[:512].split(b'\0')[0]
        author = slot[512:].split(b'\0')[0]
        if name or author or languages & (1 << i):
            require((name, author) == (b'Dirt 2', b'XITRIX'), f'Wrong title or author in slot {i}')
    for marker in (b'/env.txt', b'startup-stage.log', b'dxvk-switch.log',
                   b'NVK: vkCreateSwapchainKHR entering', b'fps,compiler', b'DIRT2_PROFILE', b'DIRT2_COUNT_CALLS',
                   b'DIRT2_DX11_STARTUP_WATCHDOG', b'DIRT2_DX11_PREFLIGHT_ONLY',
                   b'DIRT2_DX11_PERF', b'perf-hitch:', b'perf-shadow:', b'perf-update-call:',
                   b'DIRT2_LOG_', b'DIRT2_INPUT_TRACE', b'DIRT2_INPUT_SCRIPT', b'DIRT2_FRAME_DUMP',
                   b'DIRT2_DUMP_', b'DIRT2_D3D9_TESTS', b'DIRT2_SCREENSHOT_', b'RECOMP_TRACE',
                   b'minus+plus GPU capture requested'):
        require(marker not in data, f'Development feature present in NRO: {marker!r}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('platform', choices=['switch', 'switch2'])
    parser.add_argument('package', type=Path)
    args = parser.parse_args()
    switch2 = args.platform == 'switch2'
    build = Path('build') / ('switch2-release' if switch2 else 'switch-dxvk')
    dxvk = Path('build/dxvk') / ('switch2' if switch2 else 'switch-dx11')
    options = {o['name']: o['value'] for o in json.loads(
        (dxvk / 'meson-info/intro-buildoptions.json').read_text())}
    require(options['buildtype'] == 'release' and options['b_ndebug'] == 'true'
            and not options['debug'] and options['optimization'] == '3', 'Unexpected DXVK build flags')
    cache = (build / 'CMakeCache.txt').read_text().splitlines()
    for flag in ['CMAKE_BUILD_TYPE:STRING=Release', 'DIRT2_SWITCH_RELEASE:BOOL=ON',
                 'DIRT2_SWITCH_DXVK:BOOL=ON'] + (['DIRT2_SWITCH2_PERFORMANCE:BOOL=ON'] if switch2 else []):
        require(flag in cache, f'Missing release setting {flag}')
    app = 'switch/dirt2/Dirt2.nro' if switch2 else 'switch/dirt2-dx11/dirt2-dx11.nro'
    with zipfile.ZipFile(args.package) as package:
        names = package.namelist()
        require([n for n in names if n.lower().endswith('.nro')] == [app], 'Unexpected NRO set')
        require(not any(Path(n).name.lower() in ('env.txt', 'profile') for n in names),
                'Unexpected development configuration')
        data = package.read(app)
        verify_nro(data)
        digest = hashlib.sha256(data).hexdigest()
        with (build / 'dirt2.nro').open('rb') as binary:
            require(hashlib.file_digest(binary, 'sha256').hexdigest() == digest, 'Stale package')
        if switch2:
            manifest = json.loads(package.read('switch/dirt2/build-manifest.json'))
            cpu = manifest['cpu_variant']
            require(manifest['release'] and manifest['mode'] == 'game' and manifest['nro_sha256'] == digest,
                    'Invalid release manifest')
            require(cpu['tso'] and cpu['inline_guest_memory'] and 'clang' in cpu['compiler'].lower()
                    and len(cpu['chunks']) == len(Path('generated/sources.txt').read_text().splitlines()),
                    'Expected the full optimized guest archive')
            for setting in (b'DIRT2_SWITCH_STOCK_8CORE_JOBS', b'DIRT2_SWITCH_PARALLEL_UPLOAD', b'DIRT2_COM_CACHE'):
                require(setting in data, f'Missing performance setting {setting!r}')
    print(f'{args.platform} release verified, Dirt 2 by XITRIX, SHA-256 {digest}')


if __name__ == '__main__':
    main()
