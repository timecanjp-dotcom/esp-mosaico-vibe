"""Host client safety decisions using scripted RPC replies; no device access."""
from pathlib import Path
import base64
import copy
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from install_app_macos import Client, STATUS, app_bytes, validate_device


def reply(cookie=42, sequence=1, phase=2, result=0, received=512, version=1):
    return {'response': {'payload_base64': base64.b64encode(
        STATUS.pack(cookie, sequence, phase, result, received, version)).decode()}}


class InstallClientTests(unittest.TestCase):
    def test_queued_poll(self):
        calls = []
        responses = iter([reply(phase=1), reply()])
        def cli(*args):
            calls.append(args)
            return next(responses)
        client = Client(cli, 42, 0)
        with patch('install_app_macos.time.sleep'):
            self.assertEqual(client.execute(b'\x03'+bytes(4)), (512, 1))
        self.assertEqual([call[2] for call in calls], ['1', '2'])

    def test_transport_error_never_retries_submit(self):
        calls = []
        def cli(*args):
            calls.append(args)
            raise TimeoutError('unknown outcome')
        with self.assertRaises(TimeoutError):
            Client(cli, 42, 0).execute(b'x')
        self.assertEqual(len(calls), 1)

    def test_reboot_other_writer_device_error_and_timeout_stop(self):
        for response in [reply(cookie=43), reply(sequence=2), reply(result=-2),
                         reply(phase=0), reply(phase=1), {'response': {'payload_base64': 'AA=='}}]:
            with self.subTest(response=response):
                calls = []
                def cli(*args):
                    calls.append(args)
                    return response
                with self.assertRaises(RuntimeError):
                    Client(cli, 42, 0).execute(b'x', timeout=0)
                self.assertEqual(len(calls), 1)

    def test_connect_refuses_outstanding_or_bad_cookie(self):
        for response in [reply(phase=1), reply(cookie=0), reply(phase=4)]:
            with self.assertRaises(RuntimeError):
                Client.connect(lambda *args: response)

    def test_sequence_exhaustion_never_submits(self):
        with self.assertRaises(RuntimeError):
            Client(lambda *args: self.fail('must not call'), 42, 0xffffffff).execute(b'x')

    def test_device_preflight(self):
        value = {'device': {'device_id': 'board', 'boot_id': 123,
            'firmware_sha256': 'a'*64, 'project_name': 'mosaico_shell',
            'product_contract': 'esp-mosaico/v2', 'recovery_abi': 2,
            'firmware_mode': 'normal', 'queue': {'running': [], 'queued': []}},
            'inventory': {'bootloader_sha256': 'b'*64, 'partition_table_sha256': 'c'*64}}
        validate_device(value, 'board', '123', 'a'*64)
        for key, bad in [('device_id', 'other'), ('boot_id', 124),
                         ('firmware_sha256', 'd'*64), ('project_name', 'iphone_screen'),
                         ('firmware_mode', 'recovery'), ('queue', {}),
                         ('queue', {'running': ['active'], 'queued': []}),
                         ('queue', {'running': [], 'queued': ['pending']})]:
            broken = copy.deepcopy(value)
            broken['device'][key] = bad
            with self.subTest(key=key, bad=bad), self.assertRaises(RuntimeError):
                validate_device(broken, 'board', '123', 'a'*64)
        del value['inventory']['partition_table_sha256']
        with self.assertRaises(RuntimeError):
            validate_device(value, 'board', '123', 'a'*64)

    def test_app_identity(self):
        self.assertEqual(len(app_bytes('mirror')), 49)
        for name in ['../mirror', '', 'Mirror', 'a'*49]:
            with self.assertRaises(ValueError):
                app_bytes(name)


if __name__ == '__main__':
    unittest.main()
