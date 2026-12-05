"""Capture one launch attempt. Device commands are restricted to observations."""
from pathlib import Path
import argparse
import datetime
import json
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[3]
DEVICE='4553502d4952495301001c2904d08c56'
READ_ONLY={'status','list','device-status','memory','logs','crash','screenshot'}


def command(*arguments):
    if not arguments or arguments[0] not in READ_ONLY:
        raise ValueError('诊断入口禁止更新、重启、格式化或修改应用')
    args=[sys.executable,str(ROOT/'mosaico.py'),'iris',*arguments]
    if arguments[0]=='status':
        args+=['--all']
    else:
        args+=['--project',str(ROOT/'projects/mosaico_shell')]
        if arguments[0]!='list':args+=['--device-id',DEVICE]
    return args+['--json']


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dry-run',action='store_true')
    args=parser.parse_args()
    plan=[('ownership',('status',)),('discovery',('list','--details')),
          ('before',('device-status','--inventory')),('memory-before',('memory',)),
          ('launch-logs',('logs','--timeout','15')),('after',('device-status','--inventory')),
          ('memory-after',('memory',)),('crash',('crash','--archive')),
          ('screen',('screenshot','SCREENSHOT_PATH'))]
    if args.dry_run:
        print(json.dumps([command(*item) for _,item in plan],ensure_ascii=False,indent=2));return
    output=ROOT/'.codex-runs/app-container'/('launch-diagnosis-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'))
    output.mkdir(parents=True,exist_ok=False)
    print(f'诊断记录：{output}',flush=True)
    results={}
    def run(label,*arguments):
        path=output/label
        jsonl=arguments[0]=='logs'
        with path.with_suffix('.jsonl' if jsonl else '.json').open('w') as out,path.with_suffix('.log').open('w') as err:
            completed=subprocess.run(command(*arguments),cwd=ROOT,stdout=out,stderr=err,timeout=60)
        results[label]={'exit_code':completed.returncode}
        if completed.returncode:return None
        if jsonl:return {}
        return json.loads(path.with_suffix('.json').read_text())
    try:
        if run('ownership','status') is None:raise RuntimeError('无法检查设备所有权')
        discovered=run('discovery','list','--details')
        if not discovered or not any(d.get('device_id')==DEVICE and d.get('present') for d in discovered.get('devices',[])):
            raise RuntimeError('未发现指定开发板；不改选其他设备')
        before=run('before','device-status','--inventory')
        if not before or before.get('device',{}).get('device_id')!=DEVICE:
            raise RuntimeError('未取得指定设备的实时身份')
        run('memory-before','memory')
        print('现在请在开发板上点击一次「映屏」。正在记录接下来 15 秒的启动日志……',flush=True)
        run('launch-logs','logs','--timeout','15')
        after=run('after','device-status','--inventory')
        run('memory-after','memory')
        run('crash','crash','--archive')
        run('screen','screenshot',str(output/'screen.png'))
        boot_before=str(before['device'].get('boot_id'))
        boot_after=str(after.get('device',{}).get('boot_id')) if after else None
        results['observation']={'device_id':DEVICE,'boot_before':boot_before,'boot_after':boot_after,
            'reboot_observed':boot_after is not None and boot_after!=boot_before,
            'firmware_after':after.get('device',{}).get('firmware_sha256') if after else None,
            'diagnosis_complete':all(v['exit_code']==0 for v in results.values() if 'exit_code' in v)}
    except Exception as error:
        results['error']=str(error)
        print(f'诊断停止：{error}；已保存现有记录。',file=sys.stderr)
    finally:
        (output/'result.json').write_text(json.dumps(results,indent=2))
    print('记录已保存；没有执行刷机、重启或擦除。',flush=True)
    if results.get('error'):raise SystemExit(1)


if __name__=='__main__':main()
