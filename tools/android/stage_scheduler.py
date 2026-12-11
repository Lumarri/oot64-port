"""Stage ROM-free scheduler regression/control binaries built from the pinned source."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]


def main():
    build, ndk = map(Path, sys.argv[1:])
    prebuilt = ndk / 'toolchains/llvm/prebuilt/linux-x86_64'
    sources = {name: build / name for name in ('mm3d_scheduler_fixed', 'mm3d_scheduler_control')}
    sources['libc++_shared.so'] = prebuilt / 'sysroot/usr/lib/aarch64-linux-android/libc++_shared.so'
    output = ROOT / 'local/android-scheduler-stage'
    output.mkdir(exist_ok=True)
    (output / 'manifest.json').unlink(missing_ok=True)
    files = {}
    for name, source in sources.items():
        data = source.read_bytes()
        if data[:5] != b'\x7fELF\x02' or data[18:20] != b'\xb7\x00':
            raise ValueError('Scheduler input is not ELF64 ARM64')
        headers = subprocess.check_output([str(prebuilt / 'bin/llvm-readelf'), '-lW', str(source)], text=True)
        alignments = [int(line.split()[-1], 16) for line in headers.splitlines() if line.strip().startswith('LOAD ')]
        if not alignments or min(alignments) < 16384:
            raise ValueError('Scheduler input LOAD alignment is below 16 KiB')
        shutil.copy2(source, output / name)
        files[name] = {'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest(),
                       'load_alignments': alignments}
    manifest = {'base': json.loads((ROOT / 'config/android-base.json').read_text()),
                'scope': 'synthetic_scheduler_no_rom', 'files': files}
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('ROM-free scheduler regression and control staged:', output)


if __name__ == '__main__':
    main()
