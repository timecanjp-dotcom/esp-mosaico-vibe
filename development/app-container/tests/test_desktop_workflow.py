"""Exercise desktop test/restore decisions against fake mosaico.py; no USB."""
from pathlib import Path
import importlib.util,json,os,sys,tempfile,unittest
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
from test_device_workflow import FAKE
spec=importlib.util.spec_from_file_location('desktop_workflow',HERE.parent/'tools/test_desktop_device.py')
workflow=importlib.util.module_from_spec(spec);spec.loader.exec_module(workflow)

class DesktopWorkflow(unittest.TestCase):
    def exercise(self,mode):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);python=root/'.tools/host-python/bin/python'
            python.parent.mkdir(parents=True);python.write_text(FAKE.replace('PYTHON',sys.executable,1));python.chmod(0o755)
            for app in ['iphone_screen','mosaico_shell']:
                folder=root/'projects'/app;folder.mkdir(parents=True);(folder/'partitions.csv').write_text('unchanged')
            backup=root/'.codex-runs/app-container/probe-20261114-170329';backup.mkdir(parents=True)
            (backup/'restore.irisfw').write_bytes(b'saved working package')
            (backup/'before.json').write_text(json.dumps({'device':{'firmware_sha256':'original'}}))
            from unittest.mock import patch
            env=dict(MOCK_ROOT=str(root),MOCK_PRESENT='0' if mode=='offline' else '1',
                     MOCK_CAPTURE_FAIL='1' if mode=='capture-fail' else '0',
                     MOCK_UPDATE_UNKNOWN='1' if mode=='unknown' else '0')
            output=root/'evidence'
            with patch.object(workflow,'ROOT',root),patch.object(workflow,'PYTHON',python),patch.dict(os.environ,env):
                if mode=='normal':workflow.run(output)
                else:
                    with self.assertRaises((RuntimeError,AssertionError)):workflow.run(output)
            calls=[json.loads(line) for line in (root/'calls.jsonl').read_text().splitlines()]
            writes=[call for call in calls if call[:2]==['iris','system-update']]
            if mode=='offline':self.assertEqual(len(writes),0)
            elif mode=='unknown':self.assertEqual(len(writes),1)
            else:
                self.assertEqual(len(writes),2)
                self.assertIn('--bundle',writes[1]);self.assertNotIn('--project',writes[1])
                self.assertEqual(json.loads((root/'state.json').read_text())['app'],'iphone_screen')
                evidence=json.loads((output/'result.json').read_text())
                self.assertTrue(evidence['mirror_restored'])
                self.assertEqual(evidence['capture_passed'],mode=='normal')
                self.assertLess(next(i for i,c in enumerate(calls) if c[:2]==['iris','crash']),next(i for i,c in enumerate(calls) if c[:2]==['iris','system-update']))
    def test_success_restores(self):self.exercise('normal')
    def test_capture_failure_still_restores(self):self.exercise('capture-fail')
    def test_unknown_write_does_not_start_restore(self):self.exercise('unknown')
    def test_offline_does_not_write(self):self.exercise('offline')
if __name__=='__main__':unittest.main()
