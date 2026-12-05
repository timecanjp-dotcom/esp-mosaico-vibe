"""Formal System Update: diagnostic mirror -> read-only scan -> empty container.

Uses mosaico.py exclusively. Does not downgrade Vibe Mode, erase unknown data,
retry an uncertain update, install a fake mirror App or delete prior backups.
"""
from pathlib import Path
import argparse
import base64
import datetime
import hashlib
import json
import struct
import subprocess
import sys
import time
import zipfile

ROOT = Path(__file__).resolve().parents[3]
DEVICE = '4553502d4952495301001c2904d08c56'
# User explicitly authorized replacing this observed FM image on 2026-11-15.
# Do not broaden this into a generic force/ignore-current-program switch.
REPLACEABLE_FM_ELF = '7531a840462bf88166a18beffa0e13a88a8758a33a920628d4506f51a5253141'
REGION_BYTES = 0x8f0000
SCAN = struct.Struct('<4siIII32si')


def load_bundles(record):
    data = json.loads(Path(record).read_text())
    result = {item['project']: item for item in data['bundles']}
    if set(result) != {'iphone_screen', 'mosaico_shell'}:
        raise ValueError('需要诊断投屏与容器两份完整包')
    for name, item in result.items():
        path = Path(item['bundle'])
        if hashlib.sha256(path.read_bytes()).hexdigest() != item['sha256']:
            raise ValueError('更新包与已校验记录不符')
        with zipfile.ZipFile(path) as archive:
            manifest = json.loads(archive.read('manifest.json'))
            if manifest.get('schema') != 'esp-iris-system-update/0.2':
                raise ValueError('更新包协议不符')
            components = manifest['components']
            if len(components) != 2 or {c['kind'] for c in components} != {'partition_table', 'application'}:
                raise ValueError('包中含有额外数据或底层组件，停止')
            for component in components:
                content = archive.read(component['file'])
                if len(content) != component['size'] or hashlib.sha256(content).hexdigest() != component['sha256']:
                    raise ValueError('包内组件校验失败')
                expected_offset = 0x8000 if component['kind'] == 'partition_table' else 0x210000
                if component['target_offset'] != expected_offset:
                    raise ValueError('组件目标位置不符')
                if component['kind'] == 'application':
                    if (content != (ROOT/f'projects/{name}/build/{name}.bin').read_bytes()
                            or content[176:208].hex() != item['application_elf_sha256']):
                        raise ValueError('更新包不是当前已编译的程序，需重新打包')
                else:
                    table = (ROOT/f'projects/{name}/build/partition_table/partition-table.bin').read_bytes().ljust(4096, b'\xff')
                    if content != table or hashlib.sha256(table).hexdigest() != item['target_layout_sha256']:
                        raise ValueError('更新包分区表过期，需重新打包')
    return result


def require_device(value):
    device = value['device']
    queue = device.get('queue', {})
    if not (device.get('device_id') == DEVICE and device.get('boot_id')
            and device.get('product_contract') == 'esp-mosaico/v2'
            and device.get('board_id') == 'esp-mosaico' and device.get('chip_target') == 'esp32s31'
            and device.get('recovery_abi') == 2 and queue.get('running') == []
            and queue.get('queued') == []):
        raise RuntimeError('实时设备身份或空闲队列不符')
    if not all(value.get('inventory', {}).get(key)
               for key in ['bootloader_sha256', 'partition_table_sha256']):
        raise RuntimeError('缺少实时系统摘要')
    return value


def scan_reply(value):
    raw = base64.b64decode(value['response']['payload_base64'], validate=True)
    if len(raw) != SCAN.size:
        raise RuntimeError('存储扫描响应格式错误')
    magic, state, done, total, erased, digest, error = SCAN.unpack(raw)
    if magic != b'LPS1' or total != REGION_BYTES or done > total:
        raise RuntimeError('存储扫描范围或进度不符')
    if state == 3 or error:
        raise RuntimeError('存储扫描失败；不初始化或迁移')
    if state == 1:
        return False
    if state != 2 or done != total or erased != 1:
        raise RuntimeError('新存储区域非全空白或扫描未完成；保留数据并停止')
    # Cross-check the device's all-0xff flag with its independent SHA result.
    expected = hashlib.sha256()
    block = b'\xff'*4096
    for _ in range(REGION_BYTES//len(block)):
        expected.update(block)
    if digest != expected.digest():
        raise RuntimeError('空白标记与区域摘要不一致')
    return True


def migrate(cli, bundles, output):
    cli('ownership', 'status', '--all', global_status=True)
    discovery = cli('discovery', 'list', '--details', select=False)
    if not any(d.get('device_id') == DEVICE and d.get('present') for d in discovery.get('devices', [])):
        raise RuntimeError('指定开发板未连接；不改选其他设备')
    before = require_device(cli('before', 'device-status', '--inventory'))
    if before['device'].get('firmware_mode') not in ('normal', 'recovery'):
        raise RuntimeError('设备模式不符')
    if (before['device']['firmware_mode'] == 'normal'
            and before['device'].get('project_name') != 'iphone_screen'):
        device = before['device']
        if not (device.get('project_name') == 'fm92_1'
                and device.get('firmware_sha256') == REPLACEABLE_FM_ELF):
            raise RuntimeError('当前程序不是已授权替换的 FM 固件；停止，避免覆盖其他程序')
    base_table = ROOT/'submodule/esp-mosaico-utils/esp-mosaico-vibe-mode/firmware/vibe-mode/prebuilt/recovery/partition-table.bin'
    base_sha = hashlib.sha256(base_table.read_bytes().ljust(4096, b'\xff')).hexdigest()
    phone = bundles['iphone_screen']
    if before['inventory']['partition_table_sha256'] not in (base_sha, phone['target_layout_sha256']):
        raise RuntimeError('当前分区布局未经本流程识别；停止')

    def archive(prefix):
        cli(prefix+'-logs', 'logs', '--snapshot', jsonl=True)
        cli(prefix+'-crash', 'crash', '--archive')

    def update(prefix, item, prior):
        archive(prefix)
        # --bundle cannot be combined with --project. CLI uses this control
        # project's cwd; it never changes ownership by force or invokes ROM.
        value = cli(prefix+'-update', 'system-update', '--bundle', item['bundle'], bundle=True)
        operation = value.get('operation', {})
        if 'operation' in operation:
            operation = operation['operation']
        if operation.get('status') != 'succeeded' or not operation.get('result', {}).get('healthy'):
            raise RuntimeError('更新结果未确认；不重发、不启动另一项写入，检查保存的 operation')
        after = require_device(cli(prefix+'-after', 'device-status', '--inventory'))
        device = after['device']
        if (device.get('firmware_mode') != 'normal' or device.get('project_name') != item['project']
                or device.get('firmware_sha256') != item['application_elf_sha256']
                or str(device['boot_id']) == str(prior['device']['boot_id'])
                or after['inventory']['partition_table_sha256'] != item['target_layout_sha256']
                or after['inventory']['bootloader_sha256'] != prior['inventory']['bootloader_sha256']):
            raise RuntimeError('更新后的身份、布局、启动或保留区校验不符')
        return after

    diagnostic = update('diagnostic', phone, before)
    started = cli('scan-start', 'rpc', '0x4d42', '1')
    if base64.b64decode(started['response']['payload_base64'], validate=True) != b'LPB1':
        raise RuntimeError('扫描启动未确认')
    deadline = time.monotonic()+120
    while True:
        value = cli('scan', 'rpc', '0x4d42', '2')
        if scan_reply(value):
            break
        if time.monotonic() >= deadline:
            raise RuntimeError('只读扫描超时；不迁移')
        time.sleep(.2)
    current = require_device(cli('scan-confirm', 'device-status', '--inventory'))
    if (str(current['device']['boot_id']) != str(diagnostic['device']['boot_id'])
            or current['device'].get('firmware_sha256') != phone['application_elf_sha256']
            or current['inventory'] != diagnostic['inventory']):
        raise RuntimeError('扫描期间设备状态改变；停止迁移')
    container = update('container', bundles['mosaico_shell'], current)
    screenshot = cli('desktop', 'screenshot', str(output/'desktop.png'))
    if (screenshot.get('device', {}).get('device_id') != DEVICE
            or str(screenshot.get('device', {}).get('boot_id')) != str(container['device']['boot_id'])):
        raise RuntimeError('截图不属于当前容器启动')
    png = (output/'desktop.png').read_bytes()
    if (png[:8] != b'\x89PNG\r\n\x1a\n' or len(png) < 24
            or int.from_bytes(png[16:20], 'big') != 480
            or int.from_bytes(png[20:24], 'big') != 480):
        raise RuntimeError('未取得真实 480×480 容器截图')
    return {'container_ready': True, 'blank_region_verified': True,
            'device_id': DEVICE, 'boot_id': container['device']['boot_id'],
            'firmware_sha256': container['device']['firmware_sha256'],
            'mirror_migrated': False, 'power_cut_tested': False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundles', required=True, type=Path)
    args = parser.parse_args()
    bundles = load_bundles(args.bundles)  # All package validation before Gateway access.
    output = ROOT/'.codex-runs/app-container'/('migration-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'))
    output.mkdir(parents=True, exist_ok=False)
    count = 0
    print(f'运行记录：{output}', flush=True)

    def cli(name, *arguments, global_status=False, select=True, bundle=False, jsonl=False):
        nonlocal count
        count += 1
        command = [sys.executable, str(ROOT/'mosaico.py'), 'iris', *arguments]
        if not global_status:
            if not bundle:
                command += ['--project', str(ROOT/'projects/iphone_screen')]
            if select:
                command += ['--device-id', DEVICE]
        command += ['--json']
        path = output/f'{count:03d}-{name}'
        with path.with_suffix('.jsonl' if jsonl else '.json').open('w') as out, path.with_suffix('.log').open('w') as err:
            result = subprocess.run(command, cwd=ROOT/'projects/iphone_screen',
                stdout=out, stderr=err, timeout=1000 if bundle else 90)
        if result.returncode:
            raise RuntimeError(f'{name} 未完成；检查 {path}，不自动重试写入')
        if jsonl:
            return None
        value = json.loads(path.with_suffix('.json').read_text())
        if value.get('ok') is False:
            raise RuntimeError(f'{name} 返回失败')
        return value

    try:
        result = migrate(cli, bundles, output)
        (output/'result.json').write_text(json.dumps(result, indent=2))
        print('容器已启动并保存截图。独立映屏迁移和断电测试尚未完成。')
    except Exception as error:
        (output/'result.json').write_text(json.dumps({'status': 'stopped', 'error': str(error)}, indent=2))
        print(f'流程停止：{error}。保留 {output}', file=sys.stderr)
        raise SystemExit(1)


if __name__ == '__main__':
    main()
