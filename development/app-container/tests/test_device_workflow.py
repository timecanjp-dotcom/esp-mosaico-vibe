"""Exercise the exact shell workflow against a fake CLI, never real USB."""
from pathlib import Path
import json, os, shutil, subprocess, sys, tempfile, unittest
SCRIPT=Path(__file__).resolve().parents[1]/'tools/test_loader_macos.sh'
FAKE='''#!PYTHON
import json,os,sys
from pathlib import Path
if len(sys.argv)<2 or not sys.argv[1].endswith('mosaico.py'):
 os.execv(sys.executable,[sys.executable]+sys.argv[1:])
root=Path(os.environ['MOCK_ROOT']);args=sys.argv[2:]
with (root/'calls.jsonl').open('a') as f:f.write(json.dumps(args)+'\\n')
state=root/'state.json'
s=json.loads(state.read_text()) if state.exists() else {'app':'iphone_screen','boot':1}
if args[:2]==['iris','system-update']:
 if '--bundle' in args and ('--project' in args or '--skip-build' in args):sys.exit(2)
 s['app']='iphone_screen' if '--bundle' in args else 'mosaico_shell';s['boot']+=1;s['mode']='normal'
 state.write_text(json.dumps(s))
 if os.environ.get('MOCK_UPDATE_UNKNOWN')=='1':sys.exit(4)
 print(json.dumps({'ok':True,'operation':{'operation':{'status':'succeeded','result':{'healthy':True,'application_validation':{'actual':'probe','expected':'probe'}}}}}));sys.exit(0)
if args[:2]==['iris','operation-status']:
 print(json.dumps({'ok':True,'operation':{'status':os.environ.get('MOCK_OPERATION','failed')}}));sys.exit(0)
if args[:2]==['iris','list']:
 print(json.dumps({'ok':True,'devices':[{'device_id':'4553502d4952495301001c2904d08c56','present':os.environ.get('MOCK_PRESENT','1')=='1'}]}));sys.exit(0)
if args[:2]==['iris','device-status']:
 print(json.dumps({'ok':True,'inventory':{'bootloader_sha256':'retained','partition_table_sha256':'same-layout'},'device':{'device_id':'4553502d4952495301001c2904d08c56','project_name':s['app'],'firmware_mode':s.get('mode','normal'),'layout_id':'retained','product_contract':'esp-mosaico/v2','recovery_abi':2,'queue':{'running':[]},'boot_id':s['boot'],'firmware_sha256':'original' if s['app']=='iphone_screen' else 'probe'}}));sys.exit(0)
if args[:2]==['iris','screenshot']:
 if os.environ.get('MOCK_CAPTURE_FAIL')=='1':sys.exit(4)
 Path(args[2]).write_bytes(b'\\x89PNG\\r\\n\\x1a\\n'+bytes(8)+(480).to_bytes(4,'big')*2)
 print(json.dumps({'ok':True,'device':{'device_id':'4553502d4952495301001c2904d08c56','boot_id':s['boot']}}));sys.exit(0)
if args[:2]==['iris','logs'] and s['app']=='mosaico_shell':
 good=os.environ.get('MOCK_PASS')=='1'
 for message in (['probe_a v1: PASS','probe_b v1: PASS','probe_a v2: PASS','probe_b v1: PASS'] if good else ['probe_a v1: FAIL']):
  print(json.dumps({'text':'app_loader: '+message}))
 print(json.dumps({'text':'ELF loader prototype result: '+('ESP_OK' if good else 'ESP_FAIL')}));sys.exit(0)
print(json.dumps({'ok':True}))
'''
class Workflow(unittest.TestCase):
 def run_case(self, passed, present=True):
  with tempfile.TemporaryDirectory() as directory:
   root=Path(directory);script=root/'development/app-container/tools/test_loader_macos.sh';script.parent.mkdir(parents=True)
   shutil.copyfile(SCRIPT,script)
   python=root/'.tools/host-python/bin/python';python.parent.mkdir(parents=True);python.write_text(FAKE.replace('PYTHON',sys.executable,1));python.chmod(0o755)
   for app in ['iphone_screen','mosaico_shell']:
    folder=root/'projects'/app;folder.mkdir(parents=True);(folder/'partitions.csv').write_text('same immutable layout')
   b=root/'projects/iphone_screen/build';b.mkdir();(b/'iphone_screen-system-update.irisfw').write_bytes(b'original-bundle')
   main=root/'projects/mosaico_shell/main';main.mkdir();(main/'main.c').write_text('app_loader_probe()')
   env=dict(os.environ,MOCK_ROOT=str(root),MOCK_PASS='1' if passed else '0',MOCK_PRESENT='1' if present else '0')
   r=subprocess.run(['bash',str(script)],env=env,capture_output=True,text=True,encoding='utf-8',errors='backslashreplace')
   if not present:
    self.assertNotEqual(r.returncode,0)
    calls=[json.loads(l) for l in (root/'calls.jsonl').read_text().splitlines()]
    self.assertFalse(any(c[:2]==['iris','system-update'] for c in calls))
    self.assertIn('尚未执行刷机',r.stdout,r.stderr)
    self.assertIn('未发现目标开发板',r.stderr)
    return
   self.assertEqual(r.returncode,0,r.stdout+r.stderr)
   calls=[json.loads(l) for l in (root/'calls.jsonl').read_text().splitlines()]
   writes=[c for c in calls if c[:2]==['iris','system-update']]
   self.assertEqual(len(writes),2)
   self.assertIn('--bundle',writes[1]);self.assertNotIn('--project',writes[1])
   self.assertEqual(json.loads((root/'state.json').read_text())['app'],'iphone_screen')
   evidence=next((root/'.codex-runs/app-container').glob('probe-*/proof-result.json'))
   self.assertEqual(json.loads(evidence.read_text()),{'loader_passed':passed,'mirror_restored':True})
 def test_success_restores_original(self):self.run_case(True)
 def test_failed_probe_still_restores_original(self):self.run_case(False)
 def test_offline_device_stops_before_writing(self):self.run_case(False,present=False)
 def restore_case(self, mode, operation, writes):
  with tempfile.TemporaryDirectory() as directory:
   root=Path(directory);script=root/'development/app-container/tools/restore_mirror_macos.sh';script.parent.mkdir(parents=True)
   shutil.copyfile(SCRIPT.with_name('restore_mirror_macos.sh'),script)
   python=root/'.tools/host-python/bin/python';python.parent.mkdir(parents=True);python.write_text(FAKE.replace('PYTHON',sys.executable,1));python.chmod(0o755)
   (root/'projects/mosaico_shell').mkdir(parents=True)
   backup=root/'.codex-runs/app-container/probe-20261114-170329';backup.mkdir(parents=True)
   (backup/'restore.irisfw').write_bytes(b'original')
   (backup/'before.json').write_text(json.dumps({'device':{'firmware_sha256':'original','layout_id':'retained'}}))
   (root/'state.json').write_text(json.dumps({'app':'retained' if mode=='recovery' else 'iphone_screen','boot':5,'mode':mode}))
   r=subprocess.run(['bash',str(script)],env=dict(os.environ,MOCK_ROOT=str(root),MOCK_OPERATION=operation),capture_output=True,text=True)
   self.assertEqual(r.returncode==0,operation=='failed',r.stdout+r.stderr)
   calls=[json.loads(l) for l in (root/'calls.jsonl').read_text().splitlines()]
   updates=[c for c in calls if c[:2]==['iris','system-update']]
   self.assertEqual(len(updates),writes)
   if writes:
    self.assertLess(next(i for i,c in enumerate(calls) if c[:2]==['iris','crash']),next(i for i,c in enumerate(calls) if c[:2]==['iris','system-update']))
    self.assertEqual(json.loads((root/'state.json').read_text())['app'],'iphone_screen')
 def test_restore_from_retained_mode(self):self.restore_case('recovery','failed',1)
 def test_unresolved_update_blocks_restore(self):self.restore_case('recovery','outcome_unknown',0)
 def test_already_restored_skips_write(self):self.restore_case('normal','failed',0)
if __name__=='__main__':unittest.main()
