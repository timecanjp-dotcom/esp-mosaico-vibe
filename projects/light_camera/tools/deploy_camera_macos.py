#!/usr/bin/env python3
"""Deploy only the verified camera container and independent V3 via mosaico.py.
Stops on ambiguous identity/layout/ownership or an unknown write outcome.
"""
from pathlib import Path
import argparse
import base64
import datetime
import hashlib
import json
import re
import subprocess
import sys
import uuid

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'development/app-container/tools'))
from install_app_macos import Client,DeviceResultError,app_bytes
from prepare_device_package import encode_metadata
from deploy_mirror_app_macos import return_to_desktop

DEVICE='4553502d4952495301001c2904d08c56'
RUN='20261116-195348-build-6042'
TABLE='036dc08881415edd993c23f0969604c9bce179b4ade86f4449e56b0679fe790d'
PROJECT=ROOT/'projects/mosaico_shell'
PACKAGE=ROOT/'projects/light_camera/dist/3'


def preflight(resume=False):
    verified=ROOT/'projects/light_camera/.codex-runs/verified-builds'/RUN/'verified-build.json'
    report=json.loads(verified.read_text())
    if report['build_status']!='ok' or report['target']!='esp32s31':raise RuntimeError('未找到已核验构建')
    expected={record['file']:record for record in report['files']}
    current=PROJECT/'build'
    for name in ('mosaico_shell.bin','mosaico_shell.elf'):
        raw=(current/name).read_bytes();entry=expected[name]
        if len(raw)!=entry['bytes'] or hashlib.sha256(raw).hexdigest()!=entry['sha256']:
            raise RuntimeError('构建产物已改变，停止；不使用未审核固件：'+name)
    binary=(current/'mosaico_shell.bin').read_bytes()
    if len(binary)>4194304 or int.from_bytes(binary[32:36],'little')!=0xabcd5432:raise RuntimeError('固件格式/容量不符')
    firmware=binary[176:208].hex()
    if firmware!=expected['mosaico_shell.elf']['sha256']:raise RuntimeError('固件 ELF 身份与构建记录不一致')
    table=(current/'partition_table/partition-table.bin').read_bytes()
    if len(table)>4096 or hashlib.sha256(table.ljust(4096,b'\xff')).hexdigest()!=TABLE:
        raise RuntimeError('当前完整分区布局不是已核验的 4 MiB 容器布局')
    manifest=json.loads((PACKAGE/'manifest.json').read_text());elf=(PACKAGE/'app.elf').read_bytes()
    encode_metadata(manifest,elf)
    if manifest['app_id']!='light_camera' or manifest['version']!=3:raise RuntimeError('相机包身份/版本不符')
    plan={'firmware':firmware,'partition':TABLE,'manifest':manifest,'device_id':DEVICE,'build':RUN}
    if resume:
        from resume_camera_update import preflight_resume
        plan['resume']=preflight_resume(ROOT)
    return plan


def validate_live(value,plan,expected_firmware=None):
    d=value.get('device',{});inventory=value.get('inventory',{});queue=d.get('queue',{})
    if not (d.get('device_id')==plan['device_id'] and d.get('chip_target')=='esp32s31'
            and d.get('board_id')=='esp-mosaico' and d.get('project_name')=='mosaico_shell'
            and d.get('product_contract')=='esp-mosaico/v2' and d.get('recovery_abi')==2
            and d.get('firmware_mode')=='normal' and d.get('stale') is False
            and str(d.get('boot_id','')).isdecimal() and int(d['boot_id'])>0
            and re.fullmatch('[0-9a-f]{64}',d.get('firmware_sha256',''))
            and inventory.get('partition_table_sha256')==plan['partition']
            and re.fullmatch('[0-9a-f]{64}',inventory.get('bootloader_sha256',''))
            and queue.get('running')==[] and queue.get('queued')==[]):
        raise RuntimeError('实时设备身份、模式、空闲队列或布局不符；不迁移、不格式化')
    if expected_firmware and d['firmware_sha256']!=expected_firmware:raise RuntimeError('设备未运行本次已审核固件')
    return value


def mirror_version(cli):
    client=Client.connect(lambda *args:cli('mirror-query',*args))
    _,version=client.execute(b'\x05'+app_bytes('mirror'))
    if version!=1:raise RuntimeError('原投屏版本不是预期 V1，停止并保留现状')
    return version


def connection_state(cli,label):
    data=cli(label,'rpc','0x4d41','4','--payload-hex','01')
    raw=base64.b64decode(data['response']['payload_base64'],validate=True)
    if len(raw)!=128 or raw[:4]!=b'CON1':raise RuntimeError('系统网络状态协议不符')
    flags=int.from_bytes(raw[12:16],'little')
    return {'wifi_enabled':bool(flags&1),'wifi_configured':bool(flags&256)}


def deploy(cli,plan,install):
    if plan.get('resume'):
        from resume_camera_update import resume_host
        resume_host(cli,plan,ROOT,validate_live,mirror_version,connection_state)
    before=validate_live(cli('before','device-status','--inventory'),plan)
    return_to_desktop(cli)
    validate_live(cli('idle-before','device-status','--inventory'),plan)
    old_mirror=mirror_version(cli)
    connections=connection_state(cli,'connections-before')
    cli('before-logs','logs','--snapshot',jsonl=True)
    cli('before-crash','crash','--archive')
    if before['device']['firmware_sha256']!=plan['firmware']:
        # Code + embedded UI only; exact whole-table hash already matched.
        update=cli('host-update','app-update','--skip-build','--validation','elf-sha256','--timeout','600')
        op=update.get('operation',{})
        if isinstance(op.get('operation'),dict):op=op['operation']
        if op.get('status')!='succeeded' or not op.get('result',{}).get('healthy'):
            raise RuntimeError('固件更新结果尚未确认；检查已记录 operation，不重发')
    after=validate_live(cli('host-after','device-status','--inventory'),plan,plan['firmware'])
    if before['device']['firmware_sha256']!=plan['firmware'] and str(after['device']['boot_id'])==str(before['device']['boot_id']):
        raise RuntimeError('缺少更新后的新 Boot ID')
    if after['inventory']['bootloader_sha256']!=before['inventory']['bootloader_sha256']:
        raise RuntimeError('保留 bootloader 摘要变化，停止')
    if mirror_version(cli)!=old_mirror:raise RuntimeError('原投屏记录变化，停止')
    # Allow station reconnect in the background; compare saved flags, not DHCP IP.
    if connection_state(cli,'connections-after')!=connections:raise RuntimeError('系统 Wi-Fi 配置状态变化，停止')
    return_to_desktop(cli)
    client=Client.connect(lambda *args:cli('camera-query',*args))
    try:
        _,active=client.execute(b'\x05'+app_bytes('light_camera'))
    except DeviceResultError as error:
        if error.result!=1:raise
        active=None
    if active!=3:install(str(after['device']['boot_id']),plan['firmware'])
    checked=validate_live(cli('installed-after','device-status','--inventory'),plan,plan['firmware'])
    if str(checked['device']['boot_id'])!=str(after['device']['boot_id']):raise RuntimeError('安装期间设备重启，停止')
    if checked['inventory']!=after['inventory']:raise RuntimeError('安装期间底层布局/固件摘要变化')
    client=Client.connect(lambda *args:cli('camera-readback',*args))
    _,active=client.execute(b'\x05'+app_bytes('light_camera'))
    if active!=3 or mirror_version(cli)!=old_mirror:raise RuntimeError('应用版本回读不符')
    return {'status':'installed_pending_device_acceptance','device_id':DEVICE,
            'boot_id':str(after['device']['boot_id']),'firmware_sha256':plan['firmware'],
            'camera_version':3,'mirror_version':old_mirror,'connections':connections,
            'real_photo_tested':False,'phone_download_tested':False}


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check-only',action='store_true')
    p.add_argument('--resume-vibe-030',action='store_true',help='Resume the verified 0.3.0 Vibe Mode case using an application-only System Update bundle')
    args=p.parse_args()
    plan=preflight(args.resume_vibe_030)
    if args.check_only:
        print(json.dumps({'local_preflight':'passed','plan':plan,'device_contacted':False},ensure_ascii=False,indent=2));return 0
    evidence=ROOT/'projects/light_camera/.codex-runs/deploy'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    evidence.mkdir(parents=True,exist_ok=False);(evidence/'plan.json').write_text(json.dumps(plan,indent=2))
    print('部署记录：'+str(evidence),flush=True);sequence=0
    def cli(label,*arguments,global_status=False,select=True,jsonl=False):
        nonlocal sequence
        sequence+=1;prefix=evidence/f'{sequence:03d}-{label}'
        command=[sys.executable,str(ROOT/'mosaico.py'),'iris',*arguments]
        if not global_status:
            command+=['--project',str(PROJECT)]
            if select:command+=['--device-id',DEVICE]
        command+=['--json']
        timeout=660 if arguments[0] in ('app-update','system-update') else 150 if arguments[0]=='takeover' else 90
        with prefix.with_suffix('.jsonl' if jsonl else '.json').open('w') as out,prefix.with_suffix('.log').open('w') as err:
            try:result=subprocess.run(command,cwd=ROOT,stdout=out,stderr=err,timeout=timeout)
            except subprocess.TimeoutExpired as error:raise RuntimeError(f'{label} 结果未知；保留 {prefix}，不重试写入') from error
        if result.returncode:raise RuntimeError(f'{label} 未完成；检查 {prefix}，不更换设备或强制重试')
        if jsonl:return None
        value=json.loads(prefix.with_suffix('.json').read_text())
        if value.get('ok') is False:raise RuntimeError(f'{label} 返回失败；检查 {prefix}')
        return value
    def install(boot,firmware):
        # This reviewed installer validates boot/firmware before each RPC flow.
        result=subprocess.run([sys.executable,str(ROOT/'development/app-container/tools/install_app_macos.py'),
            '--device-id',DEVICE,'--expected-boot',boot,'--expected-firmware',firmware,
            'install',str(PACKAGE),'--activate'],cwd=ROOT)
        if result.returncode:raise RuntimeError('独立 App 安装未确认；检查安装记录，不自动重发')
    try:
        owners=cli('ownership','status','--all',global_status=True)
        discovery=cli('discovery','list','--details',select=False)
        if not any(d.get('device_id')==DEVICE and d.get('present') for d in discovery.get('devices',[])):
            raise RuntimeError('未发现指定开发板，停止；不选择另一块板')
        matching=[g for g in owners.get('gateways',[]) if any(c.get('device_id')==DEVICE for c in g.get('claims',[]))]
        if matching:
            owner=matching[0]
            if not owner.get('running') or not owner.get('reachable'):raise RuntimeError('旧拥有者离线或不可达，需要核验现有归属记录')
            claims=[c for c in owner.get('claims',[]) if c.get('device_id')==DEVICE]
            if any(c.get('state')!='owned' for c in claims):raise RuntimeError('设备存在未完成交接，先检查原记录')
            if Path(owner['session']['project_path']).resolve()!=PROJECT.resolve():
                transfer=str(uuid.uuid4());(evidence/'takeover.json').write_text(json.dumps({'takeover_id':transfer,'device_id':DEVICE}))
                print('请求空闲设备交接；忙碌时停止，不强制中断。',flush=True)
                cli('takeover','takeover','start','--takeover-id',transfer,'--timeout','120')
            else:cli('claim','claim')
        else:cli('claim','claim')
        # Stop if another build replaced the reviewed files during discovery.
        if preflight(args.resume_vibe_030)!=plan:raise RuntimeError('部署前本地构建或包发生变化')
        summary=deploy(cli,plan,install)
        capture=cli('desktop','screenshot',str(evidence/'desktop.png'))
        if capture.get('device',{}).get('device_id')!=DEVICE or str(capture.get('device',{}).get('boot_id'))!=summary['boot_id']:
            raise RuntimeError('截图身份不符')
        (evidence/'result.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2))
        print('容器升级与相机 V3 安装已确认，投屏和系统 Wi-Fi 状态保留。',flush=True)
        print('请在桌面切换到光影相机，开始实拍与手机扫码下载验收。',flush=True)
        print('result: '+str(evidence/'result.json'),flush=True)
        return 0
    except Exception as error:
        (evidence/'result.json').write_text(json.dumps({'status':'stopped','error':str(error),'device_acceptance':False},ensure_ascii=False,indent=2))
        print('流程停止：'+str(error),file=sys.stderr);print('result: '+str(evidence/'result.json'),flush=True);return 1

if __name__=='__main__':raise SystemExit(main())
