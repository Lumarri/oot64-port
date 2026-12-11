"""Run bounded real MM3D startup through upstream CTR services on USB Android.

Private module, code and verified RomFS are transferred to the user's phone.
No APK changes or Git publication. Guest save writes stay in a unique probe folder.
"""
from datetime import datetime, timezone
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def sha(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(chunk)
    return result.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--svc-limit', type=int, metavar='64..4096')
    parser.add_argument('--first-draw', action='store_true',help='Run the separate first-draw EGL probe and retrieve its private image')
    parser.add_argument('--reuse-report', type=Path,
                        help='Hash-verify and reuse unchanged inputs from a previous private run; savedata stays fresh')
    args = parser.parse_args()
    if args.svc_limit is None:
        args.svc_limit=4096 if args.first_draw else 64
    if not 64 <= args.svc_limit <= 4096:
        parser.error('--svc-limit must be between 64 and 4096')
    probe_stage='first-draw' if args.first_draw else 'ctr'
    executable='mm3d_first_draw_probe' if args.first_draw else 'mm3d_ctr_probe'
    manifest = json.loads((ROOT / ('local/android-'+probe_stage+'-stage/manifest.json')).read_text())
    config = json.loads((ROOT / 'config/android-base.json').read_text())
    scope = 'real_title_first_pica_draw_offscreen_not_game_boot' if args.first_draw else 'real_title_ctr_services_not_game_boot'
    if manifest['base'] != config or manifest.get('private_game_derived') is not True or manifest['scope'] != scope:
        raise ValueError('CTR staging differs from the pinned private base')
    names = {executable: probe_stage, 'code.bin': 'startup', 'process-manifest.json': 'startup',
             'libtriaevum_title_aot.so': 'title', 'libc++_shared.so': 'title', 'romfs.bin': 'extracted'}
    if set(manifest['files']) != set(names):
        raise ValueError('Unexpected CTR staging inventory')
    paths = {}
    for name, info in manifest['files'].items():
        if info['stage'] != names[name]:
            raise ValueError('Unexpected private CTR source directory')
        directory = 'extracted/mm3d-eur-rev1' if info['stage'] == 'extracted' else 'local/android-' + info['stage'] + '-stage'
        path = ROOT / directory / name
        print(f'Verifying local private {name}...', flush=True)
        if path.stat().st_size != info['bytes'] or sha(path) != info['sha256']:
            raise ValueError(f'Private input changed: {name}')
        paths[name] = path

    def adb(*args, check=True, timeout=120):
        return subprocess.run(['adb', '-d', *args], check=check, capture_output=True,
                              text=True, encoding='utf-8', errors='replace', timeout=timeout)

    adb('get-state')
    previous = None
    if args.reuse_report:
        receipt = json.loads(args.reuse_report.read_text())
        previous = receipt.get('remote_directory', '')
        reuse_scopes={scope}
        if args.first_draw:
            reuse_scopes.add('real_title_ctr_services_not_game_boot')
        if receipt.get('base_commit') != config['commit'] or receipt.get('scope') not in reuse_scopes or not re.fullmatch(
                r'/data/local/tmp/mm3d-private-(?:ctr|first-draw)-\d{8}T\d{12}Z', previous):
            raise ValueError('Reuse requires a private CTR receipt from this pinned base')
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    remote = '/data/local/tmp/mm3d-private-'+probe_stage+'-' + stamp
    adb('shell', 'mkdir', '-p', remote)
    adb('shell', 'chmod', '700', remote)
    reused = []
    reuse_methods = {}
    for name, path in paths.items():
        linked = False
        if previous:
            old_hash = adb('shell', 'sha256sum', previous + '/' + name, check=False)
            if old_hash.returncode == 0 and old_hash.stdout.split()[0] == manifest['files'][name]['sha256']:
                linked = adb('shell', 'ln', previous + '/' + name, remote + '/' + name, check=False).returncode == 0
                method = 'hard_link'
                if not linked:
                    # Some Android filesystems/SELinux policies deny hard links.
                    linked = adb('shell', 'cp', previous + '/' + name, remote + '/' + name, check=False).returncode == 0
                    method = 'device_copy'
                if linked:
                    reuse_methods[name] = method
        if linked:
            reused.append(name)
            print(f'Reusing verified private {name}...', flush=True)
        else:
            print(f'Transferring private {name} ({path.stat().st_size} bytes)...', flush=True)
            adb('push', str(path), remote + '/' + name, timeout=240)
        adb('shell', 'chmod', '700' if name.endswith('.so') or name == executable else '600', remote + '/' + name)
        actual = adb('shell', 'sha256sum', remote + '/' + name).stdout.split()[0]
        if actual != manifest['files'][name]['sha256']:
            raise ValueError(f'Phone copy differs: {name}')
    arguments = ['./'+executable, './libtriaevum_title_aot.so', './code.bin', './process-manifest.json',
                 './romfs.bin', str(args.svc_limit)]
    command = 'cd ' + shlex.quote(remote) + ' && LD_LIBRARY_PATH=. ' + ' '.join(map(shlex.quote, arguments))
    result = adb('shell', 'timeout 60 sh -c ' + shlex.quote(command), check=False)
    report = {'scope': scope, 'utc': stamp, 'base_commit': config['commit'],
              'source_manifest_sha256': manifest['source_manifest_sha256'], 'files': manifest['files'],
              'remote_directory': remote, 'remote_hashes_verified': True,
              'requested_svc_limit': args.svc_limit, 'reused_files': reused,
              'reuse_methods': reuse_methods,
              'exit_code': result.returncode, 'stdout': result.stdout, 'stderr': result.stderr,
              'model': adb('shell', 'getprop', 'ro.product.model').stdout.strip()}
    path = ROOT / 'local/android-logs' / (probe_stage+'-' + stamp + '.json')
    path.parent.mkdir(exist_ok=True)
    capture_verified=False
    probe_contract_pass=False
    if args.first_draw:
        report['presented_in_window']=False
        report['private_game_derived']=True
        try:
            outcome=json.loads(result.stdout)
            if outcome.get('scope')!=scope or outcome.get('graphics',{}).get('image_written') is not True:
                raise ValueError('The probe did not write a verified first-draw image')
            image=outcome['graphics']['image']
            probe_contract_pass=(outcome.get('pass') is True and outcome.get('boundary')=='first_draw'
                                 and outcome['graphics'].get('draws')==1)
            width,height=image['width'],image['height']
            if type(width) is not int or type(height) is not int or not 0<width*height<=16*1024*1024 or min(width,height)<=0:
                raise ValueError('Invalid private image dimensions')
            capture=path.with_suffix('.ppm')
            adb('pull',remote+'/first-draw.ppm',str(capture))
            header=f'P6\n{width} {height}\n255\n'.encode('ascii')
            payload=capture.read_bytes()
            if not payload.startswith(header) or len(payload)!=len(header)+width*height*3:
                raise ValueError('The private capture is incomplete or has a different extent')
            image_hash=sha(capture)
            remote_image_hash=adb('shell','sha256sum',remote+'/first-draw.ppm').stdout.split()[0]
            if image_hash!=remote_image_hash:
                raise ValueError('Private first-draw capture changed during transfer')
            report['image']={'file':capture.name,'sha256':image_hash,'bytes':len(payload),
                             'width':width,'height':height,'private_game_derived':True}
            capture_verified=True
        except (ValueError,KeyError,TypeError,IndexError,OSError,subprocess.SubprocessError) as error:
            report['capture_error']=str(error)
        report['capture_verified']=capture_verified
    success=result.returncode==0 and (not args.first_draw or (capture_verified and probe_contract_pass))
    report['pass']=success
    path.write_text(json.dumps(report, indent=2) + '\n')
    print(f'Private MM3D {probe_stage} startup: {"PASS" if success else "FAIL"} ({result.returncode})')
    print(f'Private report: {path}')
    if result.stdout:
        try:
            outcome = json.loads(result.stdout)
            concise = {key: value for key, value in outcome.items() if key != 'events'}
            if isinstance(concise.get('pica'), dict):
                concise['pica'] = {key: value for key, value in concise['pica'].items()
                                   if key not in ('writes', 'framebuffers')}
            print(json.dumps(concise))
            for event in outcome.get('events', [])[-12:]:
                print(json.dumps(event))
        except json.JSONDecodeError:
            print(result.stdout)
    if result.stderr:
        print(result.stderr)
    return int(not success)


if __name__ == '__main__':
    raise SystemExit(main())
