"""Exercise System Update decisions with fake mosaico.py; no USB or firmware I/O."""
from pathlib import Path
import base64
import copy
import io
import hashlib
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from migrate_container_macos import DEVICE, REGION_BYTES, SCAN, REPLACEABLE_FM_ELF, migrate, scan_reply
import migrate_container_macos as workflow

ERASED_SHA = hashlib.sha256(b'\xff'*REGION_BYTES).digest()


def scan_value(state=2, erased=1, digest=ERASED_SHA, done=REGION_BYTES):
    return {'response': {'payload_base64': base64.b64encode(
        SCAN.pack(b'LPS1', state, done, REGION_BYTES, erased, digest, 0)).decode()}}


class MigrationTests(unittest.TestCase):
    def exercise(self, mode):
        bundles = {name: {'project': name, 'bundle': name+'.irisfw',
            'application_elf_sha256': name+'-elf', 'target_layout_sha256': name+'-table'}
            for name in ['iphone_screen', 'mosaico_shell']}
        state = {'device': {'device_id': DEVICE, 'boot_id': 1,
            'product_contract': 'esp-mosaico/v2', 'board_id': 'esp-mosaico',
            'chip_target': 'esp32s31', 'recovery_abi': 2,
            'queue': {'running': [], 'queued': []}, 'firmware_mode': 'normal',
            'project_name': 'iphone_screen', 'firmware_sha256': 'old'},
            'inventory': {'bootloader_sha256': 'same-bootloader',
                          'partition_table_sha256': 'iphone_screen-table'}}
        if mode in ['authorized-fm', 'changed-fm']:
            state['device'].update(project_name='fm92_1',
                firmware_sha256=REPLACEABLE_FM_ELF if mode == 'authorized-fm' else 'different-fm-image')
        calls = []
        writes = []
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            def cli(label, *args, **kwargs):
                calls.append((label, args, kwargs))
                if args[0] == 'list':
                    return {'devices': [{'device_id': DEVICE, 'present': True}]}
                if args[0] == 'device-status':
                    value = copy.deepcopy(state)
                    if mode == 'wrong-device' and label == 'before':
                        value['device']['device_id'] = 'other'
                    if mode == 'bad-identity' and label == 'diagnostic-after':
                        value['device']['firmware_sha256'] = 'wrong'
                    if mode == 'scan-reboot' and label == 'scan-confirm':
                        value['device']['boot_id'] = 99
                    return value
                if args[0] == 'system-update':
                    self.assertTrue(kwargs.get('bundle'))
                    self.assertEqual(args[1], '--bundle')
                    writes.append(label)
                    if mode == 'unknown' and label == 'diagnostic-update':
                        raise TimeoutError('outcome unknown')
                    if mode == 'unknown-container' and label == 'container-update':
                        return {'operation': {'operation': {'status': 'outcome_unknown'}}}
                    target = 'iphone_screen' if label == 'diagnostic-update' else 'mosaico_shell'
                    state['device'].update(boot_id=state['device']['boot_id']+1,
                        firmware_mode='normal', project_name=target,
                        firmware_sha256=bundles[target]['application_elf_sha256'])
                    state['inventory']['partition_table_sha256'] = bundles[target]['target_layout_sha256']
                    return {'operation': {'operation': {'status': 'succeeded', 'result': {'healthy': True}}}}
                if label == 'scan-start':
                    return {'response': {'payload_base64': base64.b64encode(b'LPB1').decode()}}
                if label == 'scan':
                    return scan_value(erased=0 if mode == 'dirty' else 1)
                if args[0] == 'screenshot':
                    (output/'desktop.png').write_bytes(b'\x89PNG\r\n\x1a\n'+bytes(8)+(480).to_bytes(4,'big')*2)
                    return {'device': state['device']}
                return {}
            if mode in ['normal', 'authorized-fm']:
                result = migrate(cli, bundles, output)
                self.assertTrue(result['container_ready'])
                self.assertFalse(result['mirror_migrated'])
                self.assertFalse(result['power_cut_tested'])
                self.assertEqual(len(writes), 2)
            else:
                with self.assertRaises((RuntimeError, TimeoutError)):
                    migrate(cli, bundles, output)
                self.assertEqual(len(writes), 0 if mode in ['wrong-device', 'changed-fm'] else 2 if mode == 'unknown-container' else 1)
            self.assertFalse(any(args[0] in ['recover', 'app-update', 'install'] for _, args, _ in calls))
            if writes:
                archive = next(i for i, (label, _, _) in enumerate(calls) if label == 'diagnostic-crash')
                update = next(i for i, (label, _, _) in enumerate(calls) if label == 'diagnostic-update')
                self.assertLess(archive, update)

    def test_normal(self): self.exercise('normal')
    def test_authorized_fm_replacement(self): self.exercise('authorized-fm')
    def test_different_fm_image_still_refused(self): self.exercise('changed-fm')
    def test_dirty_region(self): self.exercise('dirty')
    def test_wrong_device(self): self.exercise('wrong-device')
    def test_bad_identity(self): self.exercise('bad-identity')
    def test_unknown_write(self): self.exercise('unknown')
    def test_unknown_container(self): self.exercise('unknown-container')
    def test_scan_reboot(self): self.exercise('scan-reboot')

    def test_scan_independent_hash_and_completion(self):
        self.assertTrue(scan_reply(scan_value()))
        self.assertFalse(scan_reply(scan_value(state=1, done=4096)))
        for value in [scan_value(digest=bytes(32)), scan_value(erased=0), scan_value(done=4096)]:
            with self.assertRaises(RuntimeError): scan_reply(value)

    def test_cli_paths_from_control_project_cwd(self):
        # Regression: --project paths resolve from cwd, not the workspace root.
        # Exercise the real CLI closure used by main, including bundle dispatch.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            project = root/'projects/iphone_screen'
            project.mkdir(parents=True)
            (project/'CMakeLists.txt').write_text('project(test)')
            seen = []
            def run(command, cwd, stdout, stderr, timeout):
                self.assertEqual(Path(cwd), project)
                if '--project' in command:
                    selected = Path(command[command.index('--project')+1])
                    resolved = selected if selected.is_absolute() else Path(cwd)/selected
                    self.assertEqual(resolved.resolve(), project.resolve())
                    self.assertTrue((resolved/'CMakeLists.txt').exists())
                if 'system-update' in command:
                    self.assertIn('--bundle', command)
                    self.assertNotIn('--project', command)
                seen.append(command)
                stdout.write('{"ok": true}')
                return SimpleNamespace(returncode=0)
            def exercise_cli(cli, bundles, output):
                cli('ownership', 'status', '--all', global_status=True)
                cli('discovery', 'list', '--details', select=False)
                cli('update', 'system-update', '--bundle', '/already-validated.irisfw', bundle=True)
                return {'stubbed': True}
            with patch.object(workflow, 'ROOT', root), patch.object(workflow, 'load_bundles', return_value={}), \
                 patch.object(workflow, 'migrate', side_effect=exercise_cli), \
                 patch.object(workflow.subprocess, 'run', side_effect=run), \
                 patch.object(sys, 'stdout', io.StringIO()), \
                 patch.object(sys, 'argv', ['migration', '--bundles', '/record.json']):
                workflow.main()
            self.assertEqual(len(seen), 3)


if __name__ == '__main__': unittest.main()
