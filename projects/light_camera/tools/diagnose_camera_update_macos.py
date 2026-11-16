"""Read-only evidence for the failed camera host update, using mosaico.py."""
import datetime
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
DEVICE = '4553502d4952495301001c2904d08c56'
OPERATION = '724803ac-3f94-4a27-adc9-f7175bcf4d23'


def main():
    evidence = ROOT / 'projects/light_camera/.codex-runs/diagnose' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    evidence.mkdir(parents=True, exist_ok=False)
    steps = [
        ('ownership', ['status', '--all']),
        ('discovery', ['list', '--details']),
        ('original-operation', ['operation-status', OPERATION]),
        ('live-state', ['device-status', '--inventory']),
    ]
    report = {'device_id': DEVICE, 'operation_id': OPERATION, 'read_only': True, 'steps': []}
    for label, arguments in steps:
        command = [sys.executable, str(ROOT / 'mosaico.py'), 'iris', *arguments]
        if label != 'ownership':
            command += ['--project', str(ROOT / 'projects/mosaico_shell')]
        if label == 'live-state':
            command += ['--device-id', DEVICE]
        command += ['--json']
        prefix = evidence / label
        with prefix.with_suffix('.json').open('w') as out, prefix.with_suffix('.log').open('w') as err:
            try:
                result = subprocess.run(command, cwd=ROOT, stdout=out, stderr=err, timeout=90)
                entry = {'step': label, 'exit_code': result.returncode}
            except subprocess.TimeoutExpired:
                entry = {'step': label, 'error': 'timeout; no retry'}
        try:
            entry['response'] = json.loads(prefix.with_suffix('.json').read_text())
        except (ValueError, OSError):
            entry['evidence_prefix'] = str(prefix)
        report['steps'].append(entry)
        # Failed passive ownership discovery must not be followed by contact.
        if label == 'ownership' and entry.get('exit_code') != 0:
            break
    target = evidence / 'result.json'
    target.write_text(json.dumps(report, ensure_ascii=False, indent=2))
    print('result: ' + str(target), flush=True)


if __name__ == '__main__':
    main()
