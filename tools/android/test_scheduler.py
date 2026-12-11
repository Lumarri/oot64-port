"""Run the ROM-free scheduler regression and original-source negative control over USB."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def adb(*args, check=True):
    return subprocess.run(['adb', '-d', *args], check=check, capture_output=True, text=True,
                          encoding='utf-8', errors='replace', timeout=90)


def main():
    stage = ROOT / 'local/android-scheduler-stage'
    manifest = json.loads((stage / 'manifest.json').read_text())
    config = json.loads((ROOT / 'config/android-base.json').read_text())
    names = {'mm3d_scheduler_fixed', 'mm3d_scheduler_control', 'libc++_shared.so'}
    if manifest['base'] != config or manifest['scope'] != 'synthetic_scheduler_no_rom' or set(manifest['files']) != names:
        raise ValueError('Unexpected scheduler staging inventory/base')
    for name, info in manifest['files'].items():
        data = (stage / name).read_bytes()
        if len(data) != info['bytes'] or hashlib.sha256(data).hexdigest() != info['sha256']:
            raise ValueError('Scheduler staging changed: ' + name)
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    remote = '/data/local/tmp/mm3d-scheduler-' + stamp
    adb('get-state')
    adb('shell', 'mkdir', '-p', remote)
    adb('shell', 'chmod', '700', remote)
    for name, info in manifest['files'].items():
        adb('push', str(stage / name), remote + '/' + name)
        adb('shell', 'chmod', '700', remote + '/' + name)
        if adb('shell', 'sha256sum', remote + '/' + name).stdout.split()[0] != info['sha256']:
            raise ValueError('Phone copy differs: ' + name)
    outcomes = {}
    for variant in ('fixed', 'control'):
        command = 'cd ' + shlex.quote(remote) + ' && LD_LIBRARY_PATH=. ./mm3d_scheduler_' + variant
        result = adb('shell', 'timeout 15 sh -c ' + shlex.quote(command), check=False)
        outcomes[variant] = {'exit_code': result.returncode, 'stderr': result.stderr,
                             'stdout': result.stdout}
        try:
            outcomes[variant]['result'] = json.loads(result.stdout)
        except json.JSONDecodeError:
            outcomes[variant]['result'] = {}
    fixed, control = (outcomes[name] for name in ('fixed', 'control'))

    def cases_match(outcome, expected):
        value = outcome['result']
        return (value.get('scope') == 'synthetic_scheduler_no_rom' and
                [(case.get('transition_budget'), case.get('pass')) for case in value.get('cases', [])] == expected)

    pass_fixed = fixed['exit_code'] == 0 and fixed['result'].get('pass') is True and cases_match(
        fixed, [(1, True), (2, True), (7, True), (64, True)])
    reproduced = control['exit_code'] == 1 and control['result'].get('pass') is False and cases_match(
        control, [(1, False), (2, True), (7, True), (64, True)])
    report = {'scope': manifest['scope'], 'utc': stamp, 'pass': pass_fixed and reproduced,
              'base_commit': config['commit'], 'files': manifest['files'], 'remote_directory': remote,
              'model': adb('shell', 'getprop', 'ro.product.model').stdout.strip(),
              'remote_hashes_verified': True, 'original_bug_reproduced': reproduced,
              'outcomes': outcomes}
    path = ROOT / 'local/android-logs' / ('scheduler-' + stamp + '.json')
    path.parent.mkdir(exist_ok=True)
    path.write_text(json.dumps(report, indent=2) + '\n')
    print('Scheduler regression:', 'PASS' if report['pass'] else 'FAIL')
    print('Original single-transition bug reproduced:', reproduced)
    print('ROM-free report:', path)
    for variant, outcome in outcomes.items():
        print(variant, json.dumps(outcome['result']))
        if outcome['stderr']:
            print(outcome['stderr'])
    return int(not report['pass'])


if __name__ == '__main__':
    raise SystemExit(main())
