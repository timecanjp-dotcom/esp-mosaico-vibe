"""Temporary desktop hardware smoke test through mosaico.py, then restore.
Unknown write outcomes stop immediately; never erase, force takeover or retry.
"""
from pathlib import Path
import datetime, json, os, shutil, subprocess, sys
ROOT=Path(__file__).resolve().parents[3]
PYTHON=ROOT/'.tools/host-python/bin/python'
DEVICE='4553502d4952495301001c2904d08c56'
PROJECT='projects/mosaico_shell'

def run(output):
    output=Path(output).resolve();output.mkdir(parents=True,exist_ok=False)
    print(f'桌面验证记录：{output}',flush=True)
    def cli(name,*arguments,project=True):
        args=[str(PYTHON),str(ROOT/'mosaico.py'),'iris',*arguments]
        if project:args+=['--project',PROJECT]
        args+=['--json']
        with (output/(name+'.json')).open('w') as out,(output/(name+'-error.log')).open('w') as err:
            result=subprocess.run(args,cwd=ROOT if project else ROOT/PROJECT,stdout=out,stderr=err)
        if result.returncode:raise RuntimeError(f'{name} 未完成，请保留 {output}，不要重复刷写。')
        if arguments[0]=='logs':return {'ok':True} # snapshots are JSONL events
        value=json.loads((output/(name+'.json')).read_text())
        if value.get('ok') is False:raise RuntimeError(f'{name} 返回失败')
        return value
    def status(name):
        value=cli(name,'device-status','--inventory','--device-id',DEVICE)
        device=value['device']
        assert value.get('ok') and device.get('device_id')==DEVICE, '设备身份不符'
        assert device.get('product_contract')=='esp-mosaico/v2' and device.get('recovery_abi')==2
        assert not device.get('queue',{}).get('running'), '设备操作仍在进行，停止写入'
        assert device.get('firmware_mode') in ('normal','recovery')
        return value
    def archive(prefix):
        cli(prefix+'-logs','logs','--snapshot','--device-id',DEVICE)
        cli(prefix+'-crash','crash','--archive','--device-id',DEVICE)

    assert (ROOT/'projects/iphone_screen/partitions.csv').read_bytes()==(ROOT/PROJECT/'partitions.csv').read_bytes(), '分区布局已变化，停止'
    backup=ROOT/'.codex-runs/app-container/probe-20261114-170329'
    shutil.copyfile(backup/'restore.irisfw',output/'restore.irisfw')
    expected=json.loads((backup/'before.json').read_text())['device']['firmware_sha256']
    cli('ownership','status','--all',project=False)
    discovery=cli('discovery','list','--details')
    assert any(d.get('device_id')==DEVICE and d.get('present') for d in discovery.get('devices',[])), '未发现开发板 USB 连接，尚未刷机'
    before=status('before');old=before['device']
    assert old.get('firmware_mode')=='normal' and old.get('project_name')=='iphone_screen'
    assert old.get('firmware_sha256')==expected, '当前投屏版本与备份不符，停止'
    archive('before')
    print('临时启动方屏桌面，保存截图后自动恢复原投屏固件。',flush=True)
    # A failing update never enters the restore branch below: resolve its
    # operation record first, rather than initiating a competing write.
    update=cli('desktop-update','system-update','--device-id',DEVICE)
    op=update.get('operation',{}).get('operation',{})
    assert op.get('status')=='succeeded' and op.get('result',{}).get('healthy'), '更新结果未确认，停止'
    board=status('desktop-status');current=board['device']
    assert current.get('firmware_mode')=='normal' and current.get('project_name')=='mosaico_shell'
    assert current['boot_id']!=old['boot_id']
    validation=op['result']['application_validation']
    assert validation.get('actual')==current.get('firmware_sha256')==validation.get('expected'), '目标固件校验不符'
    for field in ['bootloader_sha256','partition_table_sha256']:
        assert board['inventory'][field]==before['inventory'][field], '保留区/分区表发生变化'

    failure=None
    try:
        cli('desktop-logs','logs','--snapshot','--device-id',DEVICE)
        capture=cli('screenshot','screenshot',str(output/'desktop.png'),'--device-id',DEVICE)
        assert capture['device']['device_id']==DEVICE and capture['device']['boot_id']==current['boot_id']
        png=(output/'desktop.png').read_bytes()
        assert png[:8]==b'\x89PNG\r\n\x1a\n' and int.from_bytes(png[16:20],'big')==480 and int.from_bytes(png[20:24],'big')==480, '截图不是 480×480 PNG'
    except Exception as error:
        failure=str(error)
        print(f'桌面采集未通过：{failure}。检查实时状态后恢复原包。',flush=True)
    # Re-confirm identity, idle queue and layout after observation before write.
    restore_before=status('restore-before')
    assert restore_before['inventory']['partition_table_sha256']==before['inventory']['partition_table_sha256']
    assert restore_before['inventory']['bootloader_sha256']==before['inventory']['bootloader_sha256']
    if restore_before['device']['firmware_mode']=='normal':
        assert restore_before['device']['project_name']=='mosaico_shell'
        assert restore_before['device']['firmware_sha256']==current['firmware_sha256'], '验证期间固件被其他操作改变，停止'
    else:
        assert board['inventory'].get('last_operation_id') and restore_before['inventory'].get('last_operation_id')==board['inventory']['last_operation_id'], '恢复模式的更新记录不符，停止'
    archive('desktop-before-restore')
    cli('restore-update','system-update','--bundle',str(output/'restore.irisfw'),'--device-id',DEVICE,project=False)
    restored=status('restored');after=restored['device']
    assert after['project_name']=='iphone_screen' and after['firmware_mode']=='normal'
    assert after['firmware_sha256']==old['firmware_sha256']
    assert after['boot_id']!=restore_before['device']['boot_id']
    for field in ['bootloader_sha256','partition_table_sha256']:
        assert restored['inventory'][field]==before['inventory'][field]
    (output/'result.json').write_text(json.dumps({'desktop_boot_ready':True,'capture_passed':failure is None,
        'capture_error':failure,'visual_review_pending':True,'mirror_restored':True},indent=2))
    print('原投屏固件已恢复，身份、固件摘要和保留区校验一致。',flush=True)
    if failure:raise RuntimeError('已恢复原投屏，但桌面采集未通过；保留记录继续排查。')
    print('桌面启动与截图采集通过，仍需检查截图及实屏显示。',flush=True)

if __name__=='__main__':
    stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    try:run(ROOT/'.codex-runs/app-container'/('desktop-'+stamp))
    except Exception as error:
        print(f'流程停止：{error}',file=sys.stderr);sys.exit(1)
