"""Package only the separate flash spans from the exact successful PIO build."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

REQUIRED = {'bootloader.bin', 'partitions.bin', 'boot_app0.bin', 'firmware.bin'}


def flash_map(log):
    sections = re.findall(r'Creating binary "firmware\.factory\.bin" with:\s*\n(.*?)'
                          r'^Successfully created combined binary image\.$', log, re.M | re.S)
    if len(sections) != 1 or log.count('Creating binary "firmware.factory.bin" with:') != 1:
        raise ValueError('Missing or ambiguous successful PlatformIO factory map')
    lines = sections[0].strip().splitlines()
    if not lines or not re.fullmatch(r'Offset\s+\|\s+File', lines[0].strip()):
        raise ValueError('Unexpected factory map header')
    parts = []
    for line in lines[1:]:
        m = re.fullmatch(r'\s*-\s*(0x[0-9a-fA-F]+)\s*\|\s*([a-z0-9_.]+)\s*', line)
        if m is None:
            raise ValueError('Unexpected factory map row')
        parts.append((int(m[1], 16), m[2]))
    if set(name for _, name in parts) != REQUIRED or len(parts) != len(REQUIRED):
        raise ValueError('Unexpected flash components; do not guess missing/extra parts')
    if len({offset for offset, _ in parts}) != len(parts):
        raise ValueError('Duplicate flash offset')
    return sorted(parts)


def verify_factory(sources, data, parts):
    end = 0
    for offset, name in parts:
        blob = sources[name].read_bytes()
        if not blob or offset < end or data[offset:offset + len(blob)] != blob:
            raise ValueError(f'Factory image does not match {name} at {offset:#x}')
        if any(b != 255 for b in data[end:offset]):
            raise ValueError('Unlisted content in factory image')
        end = offset + len(blob)
    if end != len(data):
        raise ValueError('Unlisted trailing factory data')


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def package(log, out):
    build = Path('.pio/build/eth2ro_e68')
    parts = flash_map(log.read_text())
    sources = {name: build / name for _, name in parts}
    # Arduino's builder adds this from the same framework package, even when
    # the app partition table does not use OTA. Its address comes only from CI.
    sources['boot_app0.bin'] = (Path.home() / '.platformio/packages/framework-arduinoespressif32'
                               / 'tools/partitions/boot_app0.bin')
    factory = (build / 'firmware.factory.bin').read_bytes()
    verify_factory(sources, factory, parts)
    def git(*args):
        return subprocess.check_output(['git', *args], text=True).strip()
    commit = git('rev-parse', 'HEAD')
    version = Path('include/fw_version.h').read_text().split('"')[1]
    if commit != os.environ['GITHUB_SHA'] or not re.fullmatch(r'\d{4}-\d{2}-\d{2}-[0-9a-f]{7,}', version):
        raise ValueError('Wrong checkout or invalid firmware version')
    if version.encode() + b'\0' not in (build / 'firmware.bin').read_bytes():
        raise ValueError('Version is not present in the compiled application')
    out.mkdir()
    images = []
    for offset, name in parts:
        file = out / name
        shutil.copyfile(sources[name], file)
        images.append({'offset': hex(offset), 'file': name, 'size': file.stat().st_size, 'sha256': sha(file)})
    shutil.copyfile('docs/eth2ro-e68-usb.md', out / 'README.md')
    shutil.copyfile('LICENSE', out / 'LICENSE.txt')
    shutil.copyfile('LICENSES/Apache-2.0.txt', out / 'LICENSE-Apache-2.0.txt')
    (out / 'FLASH-ARGS.txt').write_text(' '.join(f'{x["offset"]} {x["file"]}' for x in images) + '\n')
    provenance = {
        'model': 'Waveshare ESP32-P4-86-Panel-ETH-2RO; ESP32-P4 silicon v1.3; 32 MiB flash; JD9365DA / 8904ANT',
        'environment': 'eth2ro_e68',
        'platform': 'pioarduino 55.03.313; Arduino 3.3.13; ESP-IDF 5.5.6',
        'commit': commit, 'tree': git('rev-parse', 'HEAD^{tree}'), 'version': version,
        'run': f'https://github.com/{os.environ["GITHUB_REPOSITORY"]}/actions/runs/{os.environ["GITHUB_RUN_ID"]}',
        'attempt': int(os.environ['GITHUB_RUN_ATTEMPT']), 'images': images,
        'offset_source': 'PlatformIO factory image creation log, checked byte-for-byte against generated factory image',
        'factory_sha256_not_distributed': hashlib.sha256(factory).hexdigest(),
    }
    (out / 'PROVENANCE.json').write_text(json.dumps(provenance, indent=2) + '\n')
    (out / 'SHA256SUMS').write_text(''.join(f'{sha(p)}  {p.name}\n' for p in sorted(out.iterdir())))
    print(json.dumps(provenance, indent=2))


if __name__ == '__main__':
    package(Path(sys.argv[1]), Path(sys.argv[2]))
