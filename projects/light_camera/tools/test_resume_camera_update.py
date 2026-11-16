"""Fault injection for the specific 0.3.0 resume path; no device access."""
import copy
from pathlib import Path
import tempfile
import unittest
import sys
import deploy_camera_macos as deploy
import resume_camera_update as resume


class ResumeChecks(unittest.TestCase):
    def test_resume_commands_parse_in_product_cli(self):
        sys.path.insert(0,str(deploy.ROOT/'submodule/esp-mosaico-utils/mosaico-tools/tools'))
        from mosaico_cli.cli import build_parser
        for arguments,select in [(['operation-status',resume.OPERATION],False),
                                 (['device-status','--inventory'],True),
                                 (['logs','--snapshot'],True),
                                 (['crash','--archive'],True),
                                 (['system-update','--skip-build','--timeout','600'],True)]:
            command=['iris',*arguments,'--project',str(deploy.PROJECT),'--json']
            if select:command+=['--device-id',deploy.DEVICE]
            build_parser().parse_args(command)

    def fixture(self):
        plan=deploy.preflight(True)
        normal=copy.deepcopy(plan['resume']['before'])
        normal['device']['firmware_sha256']=plan['firmware']
        normal['device']['boot_id']='999'
        live=copy.deepcopy(normal)
        live['device'].update(project_name='vibe-mode',firmware_mode='recovery',app_version='0.3.0',
                              firmware_sha256=resume.VIBE_SHA,boot_id='4903202590695843813')
        live['device']['capability_names'].append('system_update')
        operation={'operation_id':resume.OPERATION,'device_id':deploy.DEVICE,'status':'failed',
                   'error':resume.FAILURE,'progress':{'stage':'recovery_connected','recovery_boot_id':'4903202590695843813'}}
        return plan,normal,live,operation

    def run_case(self,root,plan,normal,live,operation,events,unknown=False):
        def cli(label,*args,**kwargs):
            events.append(label)
            if label=='original-operation':
                self.assertIs(kwargs.get('select'),False)
                return {'operation':operation}
            if label=='resume-live':return live
            if label=='host-system-update':
                if unknown:raise RuntimeError('outcome unknown')
                return {'operation':{'status':'succeeded','result':{'healthy':True}}}
            if label=='resumed-normal':return normal
        resume.resume_host(cli,plan,root,deploy.validate_live,lambda cli:1,
                           lambda cli,label:plan['resume']['connections'])

    def test_success_and_no_replay_after_unknown(self):
        for unknown in (False,True):
            with tempfile.TemporaryDirectory() as temp:
                root=Path(temp);values=self.fixture();events=[]
                if unknown:
                    with self.assertRaisesRegex(RuntimeError,'outcome unknown'):
                        self.run_case(root,*values,events,unknown=True)
                else:self.run_case(root,*values,events)
                self.assertEqual(events.count('host-system-update'),1)
                events=[]
                with self.assertRaisesRegex(RuntimeError,'禁止重发'):
                    self.run_case(root,*values,events)
                self.assertNotIn('host-system-update',events)

    def test_changed_version_layout_or_busy_refuses(self):
        for field,value in [('app_version','0.2.1'),('stale',True),('queue',{'running':['x'],'queued':[]})]:
            with tempfile.TemporaryDirectory() as temp:
                plan,normal,live,operation=self.fixture();live['device'][field]=value;events=[]
                with self.assertRaises(RuntimeError):self.run_case(Path(temp),plan,normal,live,operation,events)
                self.assertNotIn('host-system-update',events)
        with tempfile.TemporaryDirectory() as temp:
            plan,normal,live,operation=self.fixture();live['inventory']['partition_table_sha256']='0'*64;events=[]
            with self.assertRaises(RuntimeError):self.run_case(Path(temp),plan,normal,live,operation,events)
            self.assertNotIn('host-system-update',events)

    def test_original_operation_must_be_terminal(self):
        with tempfile.TemporaryDirectory() as temp:
            plan,normal,live,operation=self.fixture();operation['status']='running';events=[]
            with self.assertRaises(RuntimeError):self.run_case(Path(temp),plan,normal,live,operation,events)
            self.assertEqual(events,['original-operation'])


if __name__=='__main__':unittest.main()
