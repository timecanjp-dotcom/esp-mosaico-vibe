"""Offline diagnostics must not confuse saved records with live readiness."""
from pathlib import Path
import json
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from audit_update_state import audit, extract_observation, extract_operation, table_digest


class UpdateAuditTests(unittest.TestCase):
    def setUp(self):
        self.status = {'device_id': 'board', 'boot_id': 123, 'firmware_mode': 'recovery',
            'app_version': '0.3.0', 'chip_target': 'esp32s31', 'board_id': 'esp-mosaico',
            'product_contract': 'esp-mosaico/v2', 'recovery_abi': 2}
        self.inventory = {'partition_table_sha256': 'a'*64}

    def test_both_mismatches(self):
        result = audit(self.status, self.inventory, '0.2.1', {'phone': 'b'*64})
        self.assertEqual(result['blockers'], ['reviewed_vibe_version_mismatch',
                         'saved_layout_not_matched_to_local_builds'])
        self.assertFalse(result['update_authorized'])

    def test_matching_records_never_authorize_write(self):
        self.status['app_version'] = '0.2.1'
        result = audit(self.status, self.inventory, '0.2.1', {'phone': 'a'*64})
        self.assertEqual(result['blockers'], [])
        self.assertFalse(result['update_authorized'])
        self.assertTrue(result['requires_live_preflight'])

    def test_unknown_operation_and_identity(self):
        self.status['recovery_abi'] = 3
        result = audit(self.status, self.inventory, '0.2.1', {},
                       {'device_id': 'board', 'status': 'waiting_recovery'})
        self.assertIn('product_identity_mismatch', result['blockers'])
        self.assertIn('saved_operation_not_terminal', result['blockers'])
        with self.assertRaises(ValueError):
            audit(self.status, self.inventory, '0.2.1', {}, {'device_id': 'other'})

    def test_reviewed_base_is_known_but_not_code_only_compatible(self):
        result = audit(self.status, self.inventory, '0.2.1',
                       {'phone': 'b'*64, 'reviewed_base': 'a'*64})
        self.assertEqual(result['matching_local_layouts'], ['reviewed_base'])
        self.assertEqual(result['code_only_update_matches'], {'phone': False})
        self.assertNotIn('saved_layout_not_matched_to_local_builds', result['blockers'])

    def test_parse_official_json_and_jsonl_logs(self):
        with tempfile.TemporaryDirectory() as directory:
            file = Path(directory)/'raw.log'
            file.write_text('some CLI command\n'+json.dumps({'device_id': 'board', 'inventory': self.inventory})
                            +'\n'+json.dumps(self.status)+'\nexit_code=0\n')
            self.assertEqual(extract_observation(file, 'board'), (self.status, self.inventory))
            with self.assertRaises(ValueError):
                extract_observation(file, 'other')
            file.write_text(json.dumps({'device': self.status, 'inventory': self.inventory}))
            self.assertEqual(extract_observation(file, 'board'), (self.status, self.inventory))
            op = {'operation_id': 'op', 'device_id': 'board', 'status': 'failed'}
            file.write_text(json.dumps({'operation': {'operation': op}}))
            self.assertEqual(extract_operation(file, 'board'), op)

    def test_table_padding(self):
        with tempfile.TemporaryDirectory() as directory:
            file = Path(directory)/'table.bin'
            file.write_bytes(b'abc')
            short = table_digest(file)
            file.write_bytes(b'abc'+b'\xff'*4093)
            self.assertEqual(table_digest(file), short)
            file.write_bytes(b'x'*4097)
            with self.assertRaises(ValueError):
                table_digest(file)


if __name__ == '__main__':
    unittest.main()
