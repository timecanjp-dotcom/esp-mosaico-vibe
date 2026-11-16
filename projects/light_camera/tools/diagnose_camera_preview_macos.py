"""Capture camera failure evidence through mosaico.py; no update/reboot/RPC writes."""
import datetime
import json
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[3]
DEVICE='4553502d4952495301001c2904d08c56'


def main():
    evidence=ROOT/'projects/light_camera/.codex-runs/camera-diagnose'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    evidence.mkdir(parents=True,exist_ok=False)
    steps=[('ownership',['status','--all'],False),('discovery',['list','--details'],False),
           ('live',['device-status','--inventory'],True),('logs',['logs','--snapshot'],True),
           ('desktop-status',['rpc','0x4d41','4'],True),('camera-screen',['screenshot',str(evidence/'camera.png')],True)]
    report={'device_id':DEVICE,'read_only':True,'steps':[]}
    for label,args,select in steps:
        command=[sys.executable,str(ROOT/'mosaico.py'),'iris',*args,'--json']
        if label!='ownership':command+=['--project',str(ROOT/'projects/mosaico_shell')]
        if select:command+=['--device-id',DEVICE]
        suffix='.jsonl' if label=='logs' else '.json'
        with (evidence/(label+suffix)).open('w') as out,(evidence/(label+'.log')).open('w') as err:
            try:
                result=subprocess.run(command,cwd=ROOT,stdout=out,stderr=err,timeout=90)
                entry={'step':label,'exit_code':result.returncode}
            except subprocess.TimeoutExpired:entry={'step':label,'error':'timeout; no retry'}
        if label!='logs':
            try:entry['response']=json.loads((evidence/(label+suffix)).read_text())
            except ValueError:pass
        report['steps'].append(entry)
        if label in ('ownership','live') and entry.get('exit_code')!=0:break
    target=evidence/'result.json';target.write_text(json.dumps(report,ensure_ascii=False,indent=2))
    print('result: '+str(target),flush=True)


if __name__=='__main__':main()
