"""Install independent Apps through mosaico.py only; never writes firmware/layout.

Requires a previously deployed container with the upload RPC service. An unknown
outcome stops the workflow; evidence is retained and no automatic retry/erase runs.
"""
from pathlib import Path
import argparse
import base64
import datetime
import json
import re
import secrets
import struct
import subprocess
import sys
import time
from prepare_device_package import encode_metadata

ROOT = Path(__file__).resolve().parents[3]
SERVICE = '0x4d41'
STATUS = struct.Struct('<IIIiII')

class DeviceResultError(RuntimeError):
    def __init__(self, result):
        self.result=result
        super().__init__(f'安装服务拒绝请求：{result}；保留所有记录和残留文件')


class Client:
    def __init__(self, cli, cookie, sequence):
        self.cli, self.cookie, self.sequence = cli, cookie, sequence

    @staticmethod
    def decode(value):
        payload = base64.b64decode(value['response']['payload_base64'], validate=True)
        if len(payload) != STATUS.size:
            raise RuntimeError('安装服务响应格式不符')
        return STATUS.unpack(payload)

    @classmethod
    def connect(cls, cli):
        cookie, sequence, phase, *_ = cls.decode(cli('rpc', SERVICE, '2'))
        if not cookie or phase not in (0, 2):
            raise RuntimeError('设备有尚未完成的安装请求，停止写入')
        return cls(cli, cookie, sequence)

    def execute(self, payload, timeout=60):
        if self.sequence == 0xffffffff:
            raise RuntimeError('安装请求序号已耗尽')
        self.sequence += 1
        wire = struct.pack('<II', self.cookie, self.sequence) + payload
        value = self.cli('rpc', SERVICE, '1', '--payload-hex', wire.hex())
        deadline = time.monotonic() + timeout
        while True:
            cookie, sequence, phase, result, received, version = self.decode(value)
            if cookie != self.cookie or sequence != self.sequence:
                raise RuntimeError('设备已重启或有其他客户端提交请求；停止写入')
            if phase == 2:
                if result:
                    raise DeviceResultError(result)
                return received, version
            if phase != 1 or time.monotonic() >= deadline:
                raise RuntimeError('请求结果未确认；停止写入，不自动重发')
            time.sleep(0.05)
            value = self.cli('rpc', SERVICE, '2')


def app_bytes(app):
    if not re.fullmatch(r'[a-z][a-z0-9_]{0,47}', app):
        raise ValueError('无效应用 ID')
    return app.encode().ljust(49, b'\0')


def validate_device(value, device_id, boot, firmware):
    device = value.get('device', {})
    queue = device.get('queue')
    if not (device.get('device_id') == device_id
            and str(device.get('boot_id')) == boot
            and device.get('firmware_sha256') == firmware
            and device.get('project_name') == 'mosaico_shell'
            and device.get('product_contract') == 'esp-mosaico/v2'
            and device.get('recovery_abi') == 2
            and device.get('firmware_mode') == 'normal'
            and isinstance(queue, dict) and queue.get('running') == []
            and queue.get('queued') == []):
        raise RuntimeError('身份、启动状态、固件或操作队列不符；停止写入')
    inventory = value.get('inventory', {})
    if not all(re.fullmatch(r'[0-9a-f]{64}', inventory.get(key, ''))
               for key in ['bootloader_sha256', 'partition_table_sha256']):
        raise RuntimeError('缺少保留固件/分区表的实时摘要；停止写入')
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--device-id', required=True)
    parser.add_argument('--expected-boot', required=True)
    parser.add_argument('--expected-firmware', required=True)
    commands = parser.add_subparsers(dest='command', required=True)
    install = commands.add_parser('install')
    install.add_argument('source', type=Path, help='含 manifest.json 和 app.elf 的源包')
    install.add_argument('--activate', action='store_true')
    activate = commands.add_parser('activate')
    activate.add_argument('app')
    activate.add_argument('version', type=int)
    query = commands.add_parser('query')
    query.add_argument('app')
    uninstall = commands.add_parser('uninstall')
    uninstall.add_argument('app')
    uninstall.add_argument('--erase-data', action='store_true', help='一并删除应用数据，默认保留')
    release = commands.add_parser('release')
    release.add_argument('token', type=lambda text: int(text, 0))
    args = parser.parse_args()
    # Validate all local input before starting a Gateway or touching a device.
    if args.command == 'install':
        manifest = json.loads((args.source / 'manifest.json').read_text())
        elf = (args.source / 'app.elf').read_bytes()
        metadata = encode_metadata(manifest, elf)
        app, version = manifest['app_id'], manifest['version']
    elif args.command in ('activate', 'query', 'uninstall'):
        app = args.app
        app_bytes(app)
        if args.command == 'activate' and not 1 <= args.version <= 0xffffffff:
            raise ValueError('无效版本')
    elif not 1 <= args.token <= 0xffffffff:
        raise ValueError('无效上传 token')
    evidence = ROOT / '.codex-runs/app-container' / (
        'install-' + datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'))
    evidence.mkdir(parents=True, exist_ok=False)
    print(f'安装记录：{evidence}', flush=True)
    count = 0

    def cli(*arguments, global_status=False, select=True):
        nonlocal count
        count += 1
        command = [sys.executable, str(ROOT / 'mosaico.py'), 'iris', *arguments]
        if not global_status:
            command += ['--project', str(ROOT/'projects/mosaico_shell')]
            if select:
                command += ['--device-id', args.device_id]
        command += ['--json']
        prefix = evidence / f'{count:05d}-{arguments[0]}'
        with prefix.with_suffix('.json').open('w') as out, prefix.with_suffix('.log').open('w') as err:
            completed = subprocess.run(command, cwd=ROOT, stdout=out, stderr=err, timeout=90)
        if completed.returncode:
            raise RuntimeError(f'命令未完成：{arguments[0]}；停止写入，检查 {prefix}')
        value = json.loads(prefix.with_suffix('.json').read_text())
        if value.get('ok') is False:
            raise RuntimeError(f'命令失败：{arguments[0]}')
        return value

    def check_device(name):
        value = cli('device-status', '--inventory')
        try:
            return validate_device(value, args.device_id, args.expected_boot, args.expected_firmware)
        except RuntimeError as error:
            raise RuntimeError(f'{name}：{error}') from error

    try:
        cli('status', '--all', global_status=True)  # Passive ownership evidence; never force takeover.
        discovery = cli('list', '--details', select=False)
        if not any(d.get('device_id') == args.device_id and d.get('present')
                   for d in discovery.get('devices', [])):
            raise RuntimeError('未发现指定开发板，停止；不选择其他设备')
        # Explicit selection relies on mosaico.py ownership arbitration, with no USB fallback.
        before = check_device('安装前')
        if args.command != 'query':
            cli('crash', '--archive')
            # Keep the logs snapshot without interpreting JSONL as one JSON object.
            log_command = [sys.executable, str(ROOT/'mosaico.py'), 'iris', 'logs', '--snapshot',
                           '--project', str(ROOT/'projects/mosaico_shell'), '--device-id', args.device_id, '--json']
            with (evidence/'before-logs.jsonl').open('w') as out, (evidence/'before-logs.log').open('w') as err:
                subprocess.run(log_command, cwd=ROOT, stdout=out, stderr=err, timeout=30, check=True)
        client = Client.connect(cli)
        if args.command == 'install':
            token = secrets.randbelow(0xffffffff) + 1
            (evidence/'upload.json').write_text(json.dumps({'token': token, 'app': app, 'version': version}))
            client.execute(b'\x01'+struct.pack('<I', token)+metadata)
            for offset in range(0, len(elf), 512):
                received, _ = client.execute(b'\x02'+struct.pack('<II', token, offset)+elf[offset:offset+512])
                if received != min(offset+512, len(elf)):
                    raise RuntimeError('上传字节数不符')
            client.execute(b'\x03'+struct.pack('<I', token))
            if args.activate:
                client.execute(b'\x04'+app_bytes(app)+struct.pack('<I', version))
                _, active = client.execute(b'\x05'+app_bytes(app))
                if active != version:
                    raise RuntimeError('激活版本不符')
        elif args.command == 'activate':
            client.execute(b'\x04'+app_bytes(app)+struct.pack('<I', args.version))
            _, active = client.execute(b'\x05'+app_bytes(app))
            if active != args.version:
                raise RuntimeError('回读激活版本不符')
        elif args.command == 'uninstall':
            client.execute(b'\x07'+app_bytes(app)+bytes([args.erase_data]))
            try:
                client.execute(b'\x05'+app_bytes(app))
            except DeviceResultError as error:
                if error.result!=1: raise
            else: raise RuntimeError('卸载后仍有活动应用')
        elif args.command == 'query':
            _, active = client.execute(b'\x05'+app_bytes(app))
            print(f'{app} 当前活动版本：{active}')
        else:
            client.execute(b'\x06'+struct.pack('<I', args.token))
        after = check_device('安装后')
        for field in ['bootloader_sha256', 'partition_table_sha256']:
            if not before['inventory'].get(field) or before['inventory'][field] != after['inventory'].get(field):
                raise RuntimeError('保留固件/分区布局摘要不符')
        (evidence/'result.json').write_text(json.dumps({'status': 'succeeded', 'command': args.command,
            'device_id': args.device_id, 'boot_id': args.expected_boot,
            'firmware_sha256': args.expected_firmware}, indent=2))
        print('操作完成；此结果不代表应用功能或真实掉电验证已通过。')
    except Exception as error:
        (evidence/'result.json').write_text(json.dumps({'status': 'stopped', 'error': str(error)}, indent=2))
        raise


if __name__ == '__main__':
    main()
