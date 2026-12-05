"""Exercise the shared controller through real simulator pointer input."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'projects/mosaico_shell/managed_components/espressif__esp-gsp/tools/sim_bridge'))
from rpc_client import Peer
p=argparse.ArgumentParser();p.add_argument('--build-dir',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
args=p.parse_args();args.output.mkdir(parents=True,exist_ok=True)
assets=args.build_dir/'radio_backend_assets'
results=[]
for case in ['normal','no-wifi','stream-error']:
    out=args.output/case;out.mkdir(exist_ok=True);ready=out/'ready.json';ready.unlink(missing_ok=True)
    state=out/'state.json';state.unlink(missing_ok=True)
    env={'PATH':'/usr/bin:/bin','HOME':str(Path.home()),'TMPDIR':'/tmp','LANG':'en_US.UTF-8','RADIO_SIM_STATE':str(state)}
    if case=='no-wifi':env['RADIO_SIM_NO_WIFI']='1'
    if case=='stream-error':env['RADIO_SIM_STREAM_ERROR']='1'
    with (out/'sim.log').open('w') as log:
        sim=subprocess.Popen([str(ROOT/'.tools/gsp/sim-1.5.1/sim'),'--bundle',str(assets/'app.gspb'),
            '--headless','--frames','0','--backend-enable','--backend-required','--api-enable','--ready-file',str(ready)],
            env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=log)
        backend=None
        try:
            deadline=time.monotonic()+10
            while not ready.exists():
                if sim.poll() is not None or time.monotonic()>deadline:raise RuntimeError('Simulator not ready')
                time.sleep(.05)
            endpoint=json.loads(ready.read_text())['backend']
            backend=subprocess.Popen([str(args.build_dir/'radio_backend'),'--endpoint',endpoint],env=env,stdout=log,stderr=log)
            peer=Peer(sim.stdout,sim.stdin)
            def call(method,params):
                reply=peer.call(method,params)
                if 'error' in reply:raise RuntimeError(reply)
                return reply.get('result')
            def wait_state(predicate):
                deadline=time.monotonic()+5
                while time.monotonic()<deadline:
                    if state.exists():
                        try:
                            value=json.loads(state.read_text())
                            if predicate(value):return value
                        except json.JSONDecodeError:pass
                    time.sleep(.05)
                raise AssertionError(state.read_text() if state.exists() else 'No backend state')
            def tap(x,y):call('tap',{'x':x,'y':y})
            def capture(name):call('screenshot',{'path':str(out/(name+'.png')),'format':'png'})
            wait_state(lambda s:s['state']==0);capture('idle')
            tap(240,412)
            if case=='normal':
                wait_state(lambda s:s['state']==2 and s['station']==0);capture('playing')
                tap(394,317);wait_state(lambda s:s['state']==2 and s['station']==1);capture('next-station')
                tap(86,317);wait_state(lambda s:s['state']==2 and s['station']==0)
                tap(414,412);wait_state(lambda s:s['volume']==70)
                tap(66,412);wait_state(lambda s:s['volume']==60)
                tap(240,412);wait_state(lambda s:s['state']==0 and not s['active'])
                tap(240,412);wait_state(lambda s:s['state']==2)
                tap(410,42);call('wait',{'frames':10})
                wait_state(lambda s:not s['managing'] and s['active'] and s['state']==2)
            else:
                wait_state(lambda s:s['state']==3 and not s['active']);capture('error')
                tap(240,412);wait_state(lambda s:s['state']==3 and not s['active'])
            tap(40,42);final=wait_state(lambda s:s['home'] and not s['active'])
            results.append(dict(case=case,passed=True,final=final,audio='simulated'))
        finally:
            for process in [backend,sim]:
                if process is not None:
                    process.terminate()
                    try:process.wait(timeout=5)
                    except subprocess.TimeoutExpired:process.kill();process.wait()
(args.output/'result.json').write_text(json.dumps(results,indent=2)+'\n')
print('Native pointer flows passed: playback, volume, stop/restart, inactive top-right corner, home, missing Wi-Fi and stream failure/retry.')
