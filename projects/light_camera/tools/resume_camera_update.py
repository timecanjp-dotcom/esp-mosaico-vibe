"""Resume the recorded version-mismatch case via the official System Update path.

The bundle contains only the identical partition table and reviewed main_app.
No version checks or writer policies are changed. A persistent exclusive marker
prevents replay after any ambiguous System Update outcome.
"""
import base64
import hashlib
import json

OPERATION='724803ac-3f94-4a27-adc9-f7175bcf4d23'
VIBE_SHA='4cf1cefc5d13439074abfd26ac95cf9ee8924b97a92aeaddbca8824dcf6517c0'
BUNDLE_SHA='d317fce5238ff5964ad4a4611fe313a63ffa5e4e9df53ae6c32fc4a963bcb49a'
FAILURE='Live Recovery version does not match the required product version'


def preflight_resume(root):
    bundle=root/'projects/mosaico_shell/build/mosaico_shell-system-update.irisfw'
    if hashlib.sha256(bundle.read_bytes()).hexdigest()!=BUNDLE_SHA:
        raise RuntimeError('系统更新包与已检查的双组件包不符，停止')
    old=root/'projects/light_camera/.codex-runs/deploy/20261116-200929-640460'
    before=json.loads((old/'006-idle-before.json').read_text())
    connection=json.loads((old/'010-connections-before.json').read_text())
    raw=base64.b64decode(connection['response']['payload_base64'],validate=True)
    if len(raw)!=128 or raw[:4]!=b'CON1':raise RuntimeError('缺少原网络状态证据')
    flags=int.from_bytes(raw[12:16],'little')
    return {'bundle_sha256':BUNDLE_SHA,'original_operation':OPERATION,
            'before':before,'connections':{'wifi_enabled':bool(flags&1),'wifi_configured':bool(flags&256)}}


def resume_host(cli,plan,root,validate,mirror_version,connection_state):
    saved=plan['resume']
    # Re-read terminal outcome before any new write, even on repeated invocations.
    operation=cli('original-operation','operation-status',OPERATION,select=False)['operation']
    if not (operation.get('operation_id')==OPERATION and operation.get('device_id')==plan['device_id']
            and operation.get('status')=='failed' and operation.get('error')==FAILURE
            and operation.get('progress',{}).get('stage')=='recovery_connected'):
        raise RuntimeError('原操作不是已核对的写入前版本检查失败，停止')
    before=validate(saved['before'],plan)
    live=cli('resume-live','device-status','--inventory')
    d=live.get('device',{});inventory=live.get('inventory',{})
    if d.get('firmware_mode')!='normal':
        if not (d.get('device_id')==plan['device_id'] and d.get('firmware_mode')=='recovery'
                and d.get('project_name')=='vibe-mode' and d.get('app_version')=='0.3.0'
                and d.get('firmware_sha256')==VIBE_SHA and d.get('stale') is False
                and str(d.get('boot_id'))==str(operation['progress'].get('recovery_boot_id'))
                and d.get('chip_target')=='esp32s31' and d.get('board_id')=='esp-mosaico'
                and d.get('product_contract')=='esp-mosaico/v2' and d.get('recovery_abi')==2
                and 'system_update' in d.get('capability_names',[])
                and d.get('queue',{}).get('running')==[] and d.get('queue',{}).get('queued')==[]
                and inventory.get('partition_table_sha256')==plan['partition']
                and inventory.get('bootloader_sha256')==before['inventory']['bootloader_sha256']):
            raise RuntimeError('Vibe Mode 实时身份、版本、启动、布局或队列与诊断不符')
        cli('vibe-logs','logs','--snapshot',jsonl=True)
        cli('vibe-crash','crash','--archive')
        marker=root/'projects/light_camera/.codex-runs/resume-vibe-030-attempt.json'
        marker.parent.mkdir(parents=True,exist_ok=True)
        try:
            with marker.open('x') as handle:
                json.dump({'previous_operation':OPERATION,'device_id':plan['device_id'],
                           'boot_id':str(d['boot_id']),'bundle_sha256':BUNDLE_SHA},handle)
        except FileExistsError as error:
            raise RuntimeError('已有系统更新尝试；先检查其操作记录，禁止重发：'+str(marker)) from error
        result=cli('host-system-update','system-update','--skip-build','--timeout','600')
        op=result.get('operation',{})
        if isinstance(op.get('operation'),dict):op=op['operation']
        if op.get('status')!='succeeded' or not op.get('result',{}).get('healthy'):
            raise RuntimeError('系统更新未确认 healthy；停止，不重发')
        live=cli('resumed-normal','device-status','--inventory')
    current=validate(live,plan,plan['firmware'])
    if str(current['device']['boot_id']) in (str(before['device']['boot_id']),str(operation['progress'].get('recovery_boot_id'))):
        raise RuntimeError('缺少容器更新后的新 Boot ID')
    if current['inventory']['bootloader_sha256']!=before['inventory']['bootloader_sha256']:
        raise RuntimeError('保留 bootloader 摘要变化')
    if mirror_version(cli)!=1 or connection_state(cli,'resume-connections')!=saved['connections']:
        raise RuntimeError('原投屏版本或 Wi-Fi 配置状态不符，停止安装相机')
