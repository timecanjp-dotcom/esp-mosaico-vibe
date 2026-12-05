"""Offline update preflight from archived mosaico.py evidence; never accesses USB.

The result diagnoses saved observations, not current device readiness. It does
not authorize an update or alter compatibility/version checks.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re

ROOT = Path(__file__).resolve().parents[3]


def records(path):
    text = Path(path).read_text()
    try:
        value = json.loads(text)
    except json.JSONDecodeError:
        values = []
        for line in text.splitlines():
            try:
                value = json.loads(line)
            except json.JSONDecodeError:
                continue
            if isinstance(value, dict):
                values.append(value)
        return values
    return [value] if isinstance(value, dict) else []


def extract_observation(path, device_id):
    status, inventory = None, None
    for record in records(path):
        device = record.get('device', record)
        if isinstance(device, dict) and device.get('device_id') == device_id:
            if all(key in device for key in ['boot_id', 'firmware_mode', 'app_version']):
                status = device
            candidate = record.get('inventory')
            if isinstance(candidate, dict):
                inventory = candidate
    if status is None or inventory is None:
        raise ValueError('Saved evidence must contain the selected device status and inventory')
    return status, inventory


def extract_operation(path, device_id):
    operation = None
    for record in records(path):
        candidate = record
        for _ in range(3):
            if not isinstance(candidate, dict):
                break
            if candidate.get('operation_id') and candidate.get('device_id') == device_id:
                operation = candidate
                break
            candidate = candidate.get('operation')
    if operation is None:
        raise ValueError('No operation for the selected device in saved evidence')
    return operation


def table_digest(path):
    binary = Path(path).read_bytes()
    if not 1 <= len(binary) <= 4096:
        raise ValueError('Invalid partition table image length')
    return hashlib.sha256(binary.ljust(4096, b'\xff')).hexdigest()


def audit(status, inventory, expected_version, targets, operation=None):
    reasons = []
    device_id = status['device_id']
    if status.get('firmware_mode') != 'recovery':
        reasons.append('saved_device_not_in_vibe_mode')
    if status.get('app_version') != expected_version:
        reasons.append('reviewed_vibe_version_mismatch')
    if (status.get('chip_target') != 'esp32s31'
            or status.get('board_id') != 'esp-mosaico'
            or status.get('product_contract') != 'esp-mosaico/v2'
            or status.get('recovery_abi') != 2):
        reasons.append('product_identity_mismatch')
    digest = inventory.get('partition_table_sha256', '')
    if not isinstance(digest, str) or not re.fullmatch('[0-9a-f]{64}', digest):
        reasons.append('missing_partition_inventory')
    matches = [name for name, expected in targets.items() if digest == expected]
    if not matches:
        reasons.append('saved_layout_not_matched_to_local_builds')
    if operation and operation.get('status') not in ('failed', 'succeeded', 'cancelled'):
        reasons.append('saved_operation_not_terminal')
    if operation and operation.get('device_id') != device_id:
        raise ValueError('Operation/device mismatch')
    report = {
        'evidence_kind': 'archived_observation_only',
        'update_authorized': False,
        'requires_live_preflight': True,
        'device_id': device_id,
        'observed_boot_id': status.get('boot_id'),
        'observed_vibe_version': status.get('app_version'),
        'reviewed_vibe_version': expected_version,
        'observed_partition_table_sha256': digest,
        'local_partition_tables': targets,
        'matching_local_layouts': matches,
        'code_only_update_matches': {name: digest == expected for name, expected in targets.items()
                                    if name != 'reviewed_base'},
        'blockers': reasons,
        'next_steps': [
            'Use mosaico.py on an authorized host to obtain live ownership, identity, operation and inventory evidence.',
            'Identify the source/release and partition map of the installed Vibe Mode; do not relabel manifests or weaken exact-version checks.',
            'For an unmatched map, establish preserved-region/data boundaries before selecting a formal migration; never retry app-update on a different table.',
        ],
    }
    if operation:
        report['observed_operation'] = {key: operation.get(key)
            for key in ['operation_id', 'action', 'status', 'error']}
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--status', required=True, type=Path)
    parser.add_argument('--operation', type=Path)
    parser.add_argument('--device-id', required=True)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    status, inventory = extract_observation(args.status, args.device_id)
    operation = extract_operation(args.operation, args.device_id) if args.operation else None
    manifest = ROOT / 'submodule/esp-mosaico-utils/esp-mosaico-vibe-mode/firmware/vibe-mode/prebuilt/recovery/manifest.json'
    reviewed = json.loads(manifest.read_text())['version']
    targets = {name: table_digest(ROOT / f'projects/{name}/build/partition_table/partition-table.bin')
               for name in ['iphone_screen', 'mosaico_shell']}
    targets['reviewed_base'] = table_digest(manifest.parent / 'partition-table.bin')
    report = audit(status, inventory, reviewed, targets, operation)
    report['evidence_files'] = {'status': str(args.status), 'operation': str(args.operation) if args.operation else None}
    # Never replace prior evidence, including either input file.
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('x') as output:
        json.dump(report, output, indent=2)
    print(json.dumps({'observed_vibe': report['observed_vibe_version'],
                      'reviewed_vibe': reviewed, 'blockers': report['blockers'],
                      'update_authorized': False, 'report': str(args.output)}, indent=2))


if __name__ == '__main__':
    main()
