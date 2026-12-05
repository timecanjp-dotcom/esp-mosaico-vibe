"""Install/remove independent packages through official Iris RPC; no flashing."""
from pathlib import Path
import argparse
import datetime
import json
import re
import subprocess
import sys
from install_app_macos import validate_device, app_bytes
from prepare_device_package import encode_metadata

ROOT = Path(__file__).resolve().parents[3]
DEVICE = '4553502d4952495301001c2904d08c56'
SUPPORTED_TABLES = {
    '036dc08881415edd993c23f0969604c9bce179b4ade86f4449e56b0679fe790d',  # 4 MiB container
    'c1b6c21a36eaf6c40ca162353232dcd2884ebea898f417cbc0f3fe65508c29df',  # 5 MiB container
}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command')
    install = commands.add_parser('install')
    install.add_argument('source', type=Path, nargs='?')
    remove = commands.add_parser('uninstall')
    remove.add_argument('app')
    remove.add_argument('--erase-data', action='store_true')
    query = commands.add_parser('query')
    query.add_argument('app')
    args = parser.parse_args()
    operation = args.command or 'install'
    if operation == 'install':
        source = getattr(args, 'source', None)
        if source is None:
            choice = subprocess.run(['osascript', '-e',
                'POSIX path of (choose folder with prompt "选择含 manifest.json 和 app.elf 的应用包文件夹")'],
                capture_output=True, text=True)
            if choice.returncode:
                print('已取消选择，未操作设备。');return
            source = Path(choice.stdout.strip())
        source = source.expanduser().resolve()
        encode_metadata(json.loads((source/'manifest.json').read_text()),(source/'app.elf').read_bytes())
        arguments = ['install', str(source), '--activate']
    else:
        app_bytes(args.app)
        arguments = [operation, args.app]
        if operation == 'uninstall' and args.erase_data: arguments.append('--erase-data')
    folder = ROOT/'.codex-runs/app-container'/('manage-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'))
    folder.mkdir(parents=True)
    print(f'操作记录：{folder}', flush=True)
    def cli(name, *arguments, global_status=False, select=True):
        command = [sys.executable,str(ROOT/'mosaico.py'),'iris',*arguments]
        if not global_status:
            command += ['--project',str(ROOT/'projects/mosaico_shell')]
            if select: command += ['--device-id',DEVICE]
        command.append('--json')
        with (folder/(name+'.json')).open('w') as out, (folder/(name+'.log')).open('w') as err:
            subprocess.run(command,cwd=ROOT,stdout=out,stderr=err,timeout=90,check=True)
        value = json.loads((folder/(name+'.json')).read_text())
        if value.get('ok') is False: raise RuntimeError(f'{name} 返回失败')
        return value
    cli('ownership','status','--all',global_status=True)
    discovery = cli('discovery','list','--details',select=False)
    if not any(d.get('device_id')==DEVICE and d.get('present') for d in discovery.get('devices',[])):
        raise RuntimeError('未发现指定开发板')
    status = cli('before','device-status','--inventory')
    device = status['device']
    boot,firmware = str(device.get('boot_id','')),device.get('firmware_sha256','')
    if not boot.isdecimal() or int(boot)==0 or not re.fullmatch('[0-9a-f]{64}',firmware):
        raise RuntimeError('缺少有效的实时启动身份')
    validate_device(status,DEVICE,boot,firmware)
    if (status['inventory']['partition_table_sha256'] not in SUPPORTED_TABLES or device.get('stale') is not False
            or device.get('chip_target')!='esp32s31' or device.get('board_id')!='esp-mosaico'):
        raise RuntimeError('设备布局或实时身份不符，停止操作')
    print('请保持开发板停在桌面或“添加应用”页。',flush=True)
    subprocess.run([sys.executable,str(ROOT/'development/app-container/tools/install_app_macos.py'),
        '--device-id',DEVICE,'--expected-boot',boot,'--expected-firmware',firmware,*arguments],
        cwd=ROOT,check=True)

if __name__=='__main__': main()
