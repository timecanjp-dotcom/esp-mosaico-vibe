"""Render compiled grid states through the official simulator's stdio API.

Static visual evidence only. The native C backend/input test is separate.
"""
import json
from pathlib import Path
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[3]
ASSETS=ROOT/'projects/mosaico_shell/build-sim/shell_backend_assets'
sys.path.insert(0,str(ROOT/'projects/mosaico_shell/managed_components/espressif__esp-gsp/tools/sim_bridge'))
from rpc_client import Peer


def main():
    output=ROOT/'projects/light_camera/.codex-runs/desktop-grid-preview';output.mkdir(exist_ok=True)
    api=json.loads((ASSETS/'bundle_gsp.api.json').read_text())
    binds={b['name']:b['bind_id'] for b in api['scenes'][0]['binds']}
    # Avoid malformed inherited environment bytes in the local Rust renderer.
    env={'PATH':'/usr/bin:/bin','HOME':str(Path.home()),'TMPDIR':'/tmp','LANG':'en_US.UTF-8'}
    process=subprocess.Popen([str((ROOT/'.tools/gsp/sim-1.5.1/sim').resolve()),'--bundle',str(ASSETS/'app.gspb'),
                              '--headless','--api-enable','--frames','0'],env=env,
                             stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    try:
        peer=Peer(process.stdout,process.stdin)
        def call(method,params):
            result=peer.call(method,params)
            if 'error' in result:raise RuntimeError(result)
            return result
        def visible(name,value):call('set_visible',{'bind_id':binds[name],'visible':value})
        def text(name,value):call('set_text',{'bind_id':binds[name],'text':value})
        for case,apps in [('two',['light_camera','mirror']),('six',['light_camera','mirror','clock','music','weather','notes']),('empty',[])]:
            for i in range(6):
                tile='mirror_installed' if i==0 else f'app_tile{i}'
                label='mirror_name' if i==0 else f'app_label{i}'
                name='selected_name' if i==0 else f'app_name{i}'
                shown=i<len(apps);id=apps[i] if shown else ''
                visible(tile,shown);visible(label,shown)
                text(name,{'light_camera':'光影相机','mirror':'映屏'}.get(id,id))
                for kind in ['camera','mirror','generic']:
                    match=id=='light_camera' if kind=='camera' else id=='mirror' if kind=='mirror' else id not in ('light_camera','mirror','')
                    visible(f'icon{i}_{kind}',shown and match)
            visible('next_app',False);visible('empty',not apps);text('app_count',f'{len(apps)} 个应用')
            call('wait',{'frames':5});call('screenshot',{'path':str(output/(case+'.png')),'format':'png'})
        print(str(output))
    finally:
        process.terminate();process.wait(timeout=5)


if __name__=='__main__':main()
