"""Record a successful ROM-free Mesa run separately from phone evidence."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]


def record(build):
    log = ROOT / 'local/android-logs/gles-host.log'
    lines = log.read_text(encoding='utf-8').splitlines()
    outcomes = [json.loads(line[3:]) for line in lines if line.startswith('1: {')]
    first_draw = [json.loads(line[3:]) for line in lines if line.startswith('2: {')]
    if len(outcomes) != 1 or not any('100% tests passed, 0 tests failed' in line for line in lines):
        raise ValueError('The complete successful Mesa result is missing')
    result = outcomes[0]
    if len(first_draw)!=1 or first_draw[0].get('pass') is not True:
        raise ValueError('The first-draw bridge contract did not pass')
    if result.get('scope') != 'synthetic_offscreen_not_full_pica_or_gameplay':
        raise ValueError('Unexpected GLES evidence scope')
    paths = [path for directory in ('ports/android/renderer', 'ports/android/compat_probe')
             for path in (ROOT / directory).iterdir() if path.suffix in ('.cpp', '.h', '.cmake', '.txt')]
    paths += [ROOT / 'tools/android' / name for name in
              ('prepare_pica_pipeline.py', 'record_gles_host.py', 'test_gles_host.sh')]
    paths += [ROOT / 'ports/android/title_module' / name for name in
              ('ctr_pica_bridge.h','ctr_pica_bridge.cpp','ctr_gles_first_draw.h','ctr_gles_first_draw.cpp')]
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    receipt = {
        'utc': stamp, 'scope': result['scope'], 'device_test': False,
        'execution': 'WSL Linux / Mesa software rendering', 'ctest_exit_code': 0,
        'base_commit': json.loads((ROOT / 'config/android-base.json').read_text())['commit'],
        'probe_sha256': hashlib.sha256((build / 'mm3d_gles_probe').read_bytes()).hexdigest(),
        'log_sha256': hashlib.sha256(log.read_bytes()).hexdigest(),
        'source_sha256': {path.relative_to(ROOT).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
                          for path in sorted(paths)},
        'result': result,
        'first_draw_contract': first_draw[0],
    }
    output = log.parent / ('gles-host-' + stamp + '.json')
    output.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    print(f'Mesa host receipt (not a phone test): {output}')


if __name__ == '__main__':
    record(Path(sys.argv[1]))
