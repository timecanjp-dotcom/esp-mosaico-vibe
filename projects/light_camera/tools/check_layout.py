"""Static native scene QA over documented stdio API; no application backend."""
from pathlib import Path
import json
import subprocess
import sys
import argparse
ROOT=Path(__file__).resolve().parents[3]
APP=ROOT/'projects/light_camera'
ASSETS=APP/'build-sim/camera_backend_assets'
sys.path.insert(0,str(ROOT/'projects/mosaico_shell/managed_components/espressif__esp-gsp/tools/sim_bridge'))
from rpc_client import Peer
parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
out=args.output;out.mkdir(parents=True,exist_ok=True)
with (out/'native-render.log').open('w') as log:
 p=subprocess.Popen([str(ROOT/'.tools/gsp/sim-1.5.1/sim'),'--bundle',str(ASSETS/'app.gspb'),
    '--headless','--frames','0','--api-enable','--api-json',str(ASSETS/'bundle_gsp.api.json')],
    stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=log)
 try:
  peer=Peer(p.stdout,p.stdin)
  def call(method,params=None):
   reply=peer.call(method,params)
   if 'error' in reply:raise RuntimeError(reply)
   return reply.get('result')
  scene=json.loads((ASSETS/'bundle_gsp.api.json').read_text())['scenes'][0]
  binds={b['name']:b['bind_id'] for b in scene['binds']}
  def visible(name,value):call('set_visible',{'bind_id':binds[name],'visible':value})
  visible('video_visible',True);visible('camera_controls',True)
  call('set_text',{'bind_id':binds['camera_capacity'],'text':'预计可拍 2048 张'})
  call('set_text',{'bind_id':binds['camera_filter'],'text':'莱卡经典黑白'})
  call('wait',{'frames':3})
  call('screenshot',{'path':str(out/'camera-ready.png'),'format':'png'})
  call('set_text',{'bind_id':binds['camera_status'],'text':'相机不可用 请重试'})
  call('wait',{'frames':3})
  call('screenshot',{'path':str(out/'camera-no-sensor.png'),'format':'png'})
  call('wait',{'frames':3})
  print('Native static layout rendered; long labels and error layout captured; native C interaction is checked separately.')
 finally:
  p.terminate()
  try:p.wait(timeout=4)
  except subprocess.TimeoutExpired:p.kill();p.wait()
