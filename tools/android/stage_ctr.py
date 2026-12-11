"""Prepare a PRIVATE upstream CTR-service probe; reference local RomFS by hash.

Does not copy RomFS into the repository or package it in an APK.
Run in WSL after build_title.sh has staged the title/startup artifacts.
"""
import hashlib
import argparse
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def sha(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(chunk)
    return result.hexdigest()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build',type=Path)
    parser.add_argument('ndk',type=Path)
    parser.add_argument('private',type=Path)
    parser.add_argument('--first-draw',action='store_true',help='Stage the bounded EGL first-draw probe separately')
    args=parser.parse_args()
    build,ndk,private=args.build,args.ndk,args.private
    config = json.loads((ROOT / 'config/android-base.json').read_text())
    upstream = private.parent.parent / 'source/TriAevum'
    actual = subprocess.check_output(['git', '-C', str(upstream), 'rev-parse', 'HEAD'], text=True).strip()
    dirty = subprocess.check_output(['git', '-C', str(upstream), 'status', '--porcelain', '--untracked-files=no'], text=True)
    if actual != config['commit'] or dirty:
        raise ValueError('CTR staging requires the clean pinned source tree')
    title = json.loads((ROOT / 'local/android-title-stage/manifest.json').read_text())
    startup = json.loads((ROOT / 'local/android-startup-stage/manifest.json').read_text())
    if title['base'] != config or startup['base'] != config or startup['source_manifest_sha256'] != title['source_manifest_sha256']:
        raise ValueError('Private title/startup staging belongs to a different base')
    recipes = json.loads((upstream / 'titles/mm3d/forge/supported_revisions.json').read_text())['recipes']
    recipe = next(item for item in recipes if item['id'] == config['rom_recipe'])
    romfs = ROOT / 'extracted/mm3d-eur-rev1/romfs.bin'
    expected = recipe['inputs']['romfs']
    if romfs.stat().st_size != expected['bytes'] or sha(romfs) != expected['sha256']:
        raise ValueError('RomFS differs from the pinned MM3D EUR recipe')
    probe_stage='first-draw' if args.first_draw else 'ctr'
    output = ROOT / ('local/android-'+probe_stage+'-stage')
    output.mkdir(exist_ok=True)
    (output / 'manifest.json').unlink(missing_ok=True)
    source = build / ('mm3d_first_draw_probe' if args.first_draw else 'mm3d_ctr_probe')
    header = source.read_bytes()[:20]
    if header[:5] != b'\x7fELF\x02' or header[18:20] != b'\xb7\x00':
        raise ValueError('CTR probe is not ELF64 AArch64')
    readelf = ndk / 'toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf'
    headers = subprocess.check_output([str(readelf), '--program-headers', '--wide', str(source)], text=True)
    alignments = [int(line.split()[-1], 16) for line in headers.splitlines() if line.strip().startswith('LOAD ')]
    if not alignments or min(alignments) < 16384:
        raise ValueError('CTR probe LOAD alignment is below 16 KiB')
    destination = output / source.name
    shutil.copy2(source, destination)
    files = {source.name: {'stage': probe_stage, 'sha256': sha(destination),
                              'bytes': destination.stat().st_size, 'load_alignments': alignments},
             'romfs.bin': {'stage': 'extracted', **expected}}
    for name in ('code.bin', 'process-manifest.json'):
        files[name] = startup['files'][name]
    for name in ('libtriaevum_title_aot.so', 'libc++_shared.so'):
        files[name] = {'stage': 'title', **title['files'][name]}
    scope='real_title_first_pica_draw_offscreen_not_game_boot' if args.first_draw else 'real_title_ctr_services_not_game_boot'
    manifest = {'base': config, 'scope': scope,
                'private_game_derived': True, 'source_manifest_sha256': title['source_manifest_sha256'],
                'files': files}
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(f'PRIVATE {probe_stage} probe staged: {output}; verified RomFS remains in extracted/')


if __name__ == '__main__':
    main()
