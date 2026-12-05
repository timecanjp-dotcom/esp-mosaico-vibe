"""Update the installed container's service ABI, then install real mirror ELF.

Uses only mosaico.py for devices. Existing app_store/NVS and all prior versions
remain intact. Does not run the initial blank-region migration again.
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
from install_app_macos import Client, DeviceResultError, app_bytes
from prepare_device_package import encode_metadata

ROOT=Path(__file__).resolve().parents[3]
DEVICE='4553502d4952495301001c2904d08c56'
OLD_CONTAINER='3d5a487c58547d8afaeff4a44253faac41a8d2c154defc4f5ca2451c74165fbb'
INSTALLED_CONTAINER='49cc4b4405c8ed4fcbd7c7d45cf8fae1b17bd204322e023b472809665ee4b444'
DIAGNOSTIC_CONTAINER='ada5eec6091233c232036d72c855a820cb9ad53a2782d07fe9e96585f89cc79a'
MEMORY_FIXED_CONTAINER='b1b8ccc2ae20b0c3711a32a0c1c44b60095426decdd27d6b8234b09841182fa2'
MANAGEMENT_CONTAINER='51ec9db816d43946426e9ede4beb523efdf18a7fc7b5df9d65219bf0956275d4'
ORIENTATION_CONTAINER='1e966327cf24b0423e8a7a1a74cb371e4ebb75030e853da99f9ad86ff0ef2121'
ORIENTATION_QUARTER_TURN_CONTAINER='ef79884f7de5f3199c094b8bbeecb08e6b189e8568d0a14d46c7bb727df8280b'
CONTAINER_TABLE='036dc08881415edd993c23f0969604c9bce179b4ade86f4449e56b0679fe790d'
DESKTOP_STATUS=struct.Struct('<4sIIiIIIiI')


def verify_start(cli):
    def status():
        value=cli('startup-status','rpc','0x4d41','4')
        raw=base64.b64decode(value['response']['payload_base64'],validate=True)
        if len(raw)!=DESKTOP_STATUS.size:raise RuntimeError('启动诊断接口格式不符')
        magic,*fields=DESKTOP_STATUS.unpack(raw)
        if magic!=b'DPS1':raise RuntimeError('启动诊断协议不符')
        return dict(zip(['page','error','runtime_result','installed','version','free_internal','platform_error','attempts'],fields))
    before=status()
    if not before['installed'] or before['version']!=1:raise RuntimeError('映屏未在容器登记')
    expected_attempt=before['attempts']
    if before['page']==0:
        ack=cli('startup-open','rpc','0x4d41','3','--payload-hex','01')
        if base64.b64decode(ack['response']['payload_base64'],validate=True)!=b'DPA1':
            raise RuntimeError('启动请求结果未知，不重发')
        expected_attempt+=1
    elif before['page'] not in (1,2):raise RuntimeError('应用尚未退出，不能强行重新启动')
    deadline=time.monotonic()+20;ready_since=None
    while time.monotonic()<deadline:
        value=status()
        if value['attempts']>=expected_attempt:
            if value['page']==2 and value['error']==0 and value['runtime_result']==0:
                if ready_since is None:ready_since=time.monotonic()
                if time.monotonic()-ready_since>=2:return value
            else:
                ready_since=None
                if value['page'] in (0,3) and value['error']:
                    raise RuntimeError('映屏启动失败：'+json.dumps(value,ensure_ascii=False))
        time.sleep(.2)
    raise RuntimeError('启动未在时限内完成；不重复启动，保留诊断状态')


def descriptor():
    build=ROOT/'projects/mosaico_shell/build'
    binary=(build/'mosaico_shell.bin').read_bytes()
    table=(build/'partition_table/partition-table.bin').read_bytes().ljust(4096,b'\xff')
    if len(binary)<208 or len(binary)>4*1024*1024:
        raise ValueError('容器程序长度异常')
    digest=hashlib.sha256(table).hexdigest()
    if digest!=CONTAINER_TABLE:raise ValueError('此次更新不可改变现有应用存储布局')
    return binary[176:208].hex(),digest


def return_to_desktop(cli):
    def status():
        value=cli('desktop-state','rpc','0x4d41','4')
        raw=base64.b64decode(value['response']['payload_base64'],validate=True)
        if len(raw)!=DESKTOP_STATUS.size:raise RuntimeError('桌面状态协议不符')
        magic,*fields=DESKTOP_STATUS.unpack(raw)
        if magic!=b'DPS1':raise RuntimeError('桌面状态协议不符')
        return fields[0]
    if status()==0:return
    value=cli('desktop-home','rpc','0x4d41','3','--payload-hex','02')
    if base64.b64decode(value['response']['payload_base64'],validate=True)!=b'DPA1':
        raise RuntimeError('退出结果未知，不重发')
    deadline=time.monotonic()+20
    while time.monotonic()<deadline:
        if status()==0:return
        time.sleep(.2)
    raise RuntimeError('应用未退出，不更新固件')


def verify_orientation(cli):
    wire=struct.Struct('<4sIIIifff')
    deadline=time.monotonic()+6
    while time.monotonic()<deadline:
        value=cli('gravity-status','rpc','0x4d41','5')
        raw=base64.b64decode(value['response']['payload_base64'],validate=True)
        if len(raw)!=wire.size:raise RuntimeError('重力状态协议不符')
        magic,enabled,degrees,target,error,x,y,z=wire.unpack(raw)
        if magic!=b'ORI1':raise RuntimeError('重力状态协议不符')
        if not enabled:raise RuntimeError(f'重力传感器启动失败：{error}；容器和投屏保留')
        if error==0 and degrees in (0,90,180,270) and .42<=x*x+y*y+z*z<=1.82:
            return dict(enabled=True,degrees=degrees,target=target,x_g=x,y_g=y,z_g=z,
                        physical_rotation_verified=False)
        time.sleep(.2)
    raise RuntimeError('尚未取得稳定重力数据；请保持开发板静止，保留记录检查')


def run(cli,output,keep_existing=False,verify_launch=False,go_home=False):
    source=ROOT/'development/app-container/out/mirror/1'
    manifest=json.loads((source/'manifest.json').read_text())
    elf=(source/'app.elf').read_bytes()
    metadata=encode_metadata(manifest,elf)
    if manifest['app_id']!='mirror' or manifest['version']!=1:
        raise ValueError('不是预期的独立映屏包')
    expected,table=descriptor()
    if expected==OLD_CONTAINER:
        raise RuntimeError('仍是旧空容器固件；必须先完成新平台接口的完整编译')
    cli('ownership','status','--all',global_status=True)
    discovery=cli('discovery','list','--details',select=False)
    if not any(d.get('device_id')==DEVICE and d.get('present') for d in discovery.get('devices',[])):
        raise RuntimeError('指定开发板未连接')

    def status(label):
        value=cli(label,'device-status','--inventory')
        d=value['device'];q=d.get('queue',{})
        if not (d.get('device_id')==DEVICE and d.get('project_name')=='mosaico_shell'
                and d.get('firmware_mode')=='normal' and d.get('boot_id')
                and d.get('product_contract')=='esp-mosaico/v2' and d.get('recovery_abi')==2
                and d.get('chip_target')=='esp32s31' and d.get('board_id')=='esp-mosaico'
                and d.get('stale') is False
                and q.get('running')==[] and q.get('queued')==[]
                and value.get('inventory',{}).get('partition_table_sha256')==table
                and value['inventory'].get('bootloader_sha256')):
            raise RuntimeError('设备、模式、空闲状态或容器分区不符；不重新迁移/格式化')
        return value

    before=status('before')
    if before['device']['firmware_sha256'] not in (OLD_CONTAINER,INSTALLED_CONTAINER,DIAGNOSTIC_CONTAINER,MEMORY_FIXED_CONTAINER,MANAGEMENT_CONTAINER,ORIENTATION_CONTAINER,ORIENTATION_QUARTER_TURN_CONTAINER,expected):
        raise RuntimeError('当前容器固件不是本流程已确认的版本')
    if keep_existing:
        if go_home:return_to_desktop(cli)
        existing=Client.connect(lambda *args:cli('existing-app-rpc',*args))
        _,version=existing.execute(b'\x05'+app_bytes('mirror'))
        if version!=1:raise RuntimeError('修复模式仅接受已安装的映屏版本 1')
    cli('before-logs','logs','--snapshot',jsonl=True)
    cli('before-crash','crash','--archive')
    if before['device']['firmware_sha256']!=expected:
        print('更新容器的通用接口，保留应用存储和 NVS……',flush=True)
        updated=cli('host-update','system-update')
        op=updated.get('operation',{})
        if 'operation' in op:op=op['operation']
        if op.get('status')!='succeeded' or not op.get('result',{}).get('healthy'):
            raise RuntimeError('容器更新结果未知；停止，不重发、不恢复另一包')
        expected,updated_table=descriptor()
        if updated_table!=table:raise RuntimeError('更新期间本地分区布局发生变化')
        current=status('host-after')
        if (current['device']['firmware_sha256']!=expected
                or str(current['device']['boot_id'])==str(before['device']['boot_id'])):
            raise RuntimeError('容器新启动身份未通过')
    else:current=before
    if current['inventory']['bootloader_sha256']!=before['inventory']['bootloader_sha256']:
        raise RuntimeError('底层保留区摘要变化；停止')
    pinned_boot=str(current['device']['boot_id'])
    client=Client.connect(lambda *args:cli('app-rpc',*args))
    print('检查并安装独立「映屏」App……',flush=True)
    if not keep_existing:
        try:
            client.execute(b'\x05'+app_bytes('mirror'))
        except DeviceResultError as error:
            if error.result!=1:raise
        else:
            raise RuntimeError('已有映屏活动版本；停止重复安装，请检查既有安装结果')
        token=secrets_token()
        (output/'app-package.json').write_text(json.dumps({'token':token,'manifest':manifest},indent=2))
        client.execute(b'\x01'+struct.pack('<I',token)+metadata)
        for offset in range(0,len(elf),512):
            received,_=client.execute(b'\x02'+struct.pack('<II',token,offset)+elf[offset:offset+512])
            if received!=min(offset+512,len(elf)):raise RuntimeError('上传字节数不符')
        client.execute(b'\x03'+struct.pack('<I',token))
        client.execute(b'\x04'+app_bytes('mirror')+struct.pack('<I',1))
    _,version=client.execute(b'\x05'+app_bytes('mirror'))
    if version!=1:raise RuntimeError('独立映屏版本回读不符')
    after=status('after')
    if (str(after['device']['boot_id'])!=pinned_boot or after['device']['firmware_sha256']!=expected
            or after['inventory']!=current['inventory']):
        raise RuntimeError('安装期间设备/系统状态变化')
    startup=None
    if verify_launch:
        print('自动启动映屏并检查是否能稳定进入等待连接页面……',flush=True)
        try:
            startup=verify_start(cli)
        finally:
            for label,args in [('launch-logs',('logs','--snapshot')),('launch-crash',('crash','--archive')),
                               ('launch-screen',('screenshot',str(output/'launch-screen.png')))]:
                try:cli(label,*args,**({'jsonl':True} if args[0]=='logs' else {}))
                except Exception as error:print(f'{label} 采集失败：{error}',file=sys.stderr)
    time.sleep(.3)
    capture=cli('home','screenshot',str(output/'home-with-mirror.png'))
    if (capture.get('device',{}).get('device_id')!=DEVICE
            or str(capture.get('device',{}).get('boot_id'))!=pinned_boot):
        raise RuntimeError('截图启动身份不符')
    png=(output/'home-with-mirror.png').read_bytes()
    if (png[:8]!=b'\x89PNG\r\n\x1a\n' or len(png)<24
            or int.from_bytes(png[16:20],'big')!=480 or int.from_bytes(png[20:24],'big')!=480):
        raise RuntimeError('安装后未取得 480×480 截图')
    return {'mirror_installed':True,'version':1,'host_firmware_sha256':expected,
            'device_id':DEVICE,'boot_id':pinned_boot,'phone_stream_tested':False,
            'startup_verified':startup is not None,'startup':startup,
            'physical_fps_measured':False,'power_cut_tested':False}


def secrets_token():
    import secrets
    return secrets.randbelow(0xffffffff)+1


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--keep-existing',action='store_true',help='只更新宿主，保留已安装的 mirror/version1')
    parser.add_argument('--verify-start',action='store_true',help='更新后自动启动一次并归档启动诊断')
    parser.add_argument('--return-home',action='store_true',help='通过正式接口退出前台应用，更新后停在桌面')
    parser.add_argument('--verify-orientation',action='store_true',help='更新后读取重力传感器与方向状态')
    args=parser.parse_args()
    output=ROOT/'.codex-runs/app-container'/('mirror-install-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'))
    output.mkdir(parents=True,exist_ok=False)
    print(f'安装证据：{output}',flush=True)
    counter=0
    def cli(label,*arguments,global_status=False,select=True,jsonl=False):
        nonlocal counter
        counter+=1
        command=[sys.executable,str(ROOT/'mosaico.py'),'iris',*arguments]
        if not global_status:
            command+=['--project',str(ROOT/'projects/mosaico_shell')]
            if select:command+=['--device-id',DEVICE]
        command+=['--json']
        prefix=output/f'{counter:03d}-{label}'
        with prefix.with_suffix('.jsonl' if jsonl else '.json').open('w') as out,prefix.with_suffix('.log').open('w') as err:
            result=subprocess.run(command,cwd=ROOT,stdout=out,stderr=err,
                timeout=4000 if arguments[0]=='system-update' else 90)
        if result.returncode:raise RuntimeError(f'{label} 未完成；查看 {prefix}，不重复写入')
        if jsonl:return None
        value=json.loads(prefix.with_suffix('.json').read_text())
        if value.get('ok') is False:raise RuntimeError(f'{label} 返回失败')
        return value
    try:
        result=run(cli,output,args.keep_existing,args.verify_start,args.return_home)
        if args.verify_orientation:
            result['orientation']=verify_orientation(cli)
            print('重力传感器已返回有效数据；请实测四个方向、投屏与返回按钮。')
        (output/'result.json').write_text(json.dumps(result,indent=2))
        if args.verify_start:
            print('映屏已通过自动启动检查，停在等待连接页面。可连接 Mosaico-Screen 并分享 iPhone 屏幕。')
        elif args.return_home:
            print('容器已更新，已有应用保留。请在桌面使用＋或长按图标管理应用。')
        else:
            print('独立映屏已安装。请在开发板点击「映屏」，再连接 Mosaico-Screen 并分享 iPhone 屏幕。')
    except Exception as error:
        (output/'result.json').write_text(json.dumps({'status':'stopped','error':str(error)},indent=2))
        print(f'流程停止：{error}；保留 {output}',file=sys.stderr)
        raise SystemExit(1)


if __name__=='__main__':main()
