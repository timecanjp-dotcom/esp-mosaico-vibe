"""Device workflow decisions are tested with fake CLI/client; no USB access."""
from pathlib import Path
import copy
import base64
import hashlib
import io
import json
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import deploy_mirror_app_macos as deploy
from install_app_macos import DeviceResultError


class DeploymentTests(unittest.TestCase):
    def exercise(self,mode):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            source=root/'development/app-container/out/mirror/1';source.mkdir(parents=True)
            elf=bytearray(52);elf[:6]=b'\x7fELF\x01\x01';elf[18:20]=(243).to_bytes(2,'little')
            (source/'app.elf').write_bytes(elf)
            (source/'manifest.json').write_text(json.dumps(dict(schema=1,abi=2,target='esp32s31',
                app_id='mirror',version=1,executable='app.elf',size=52,sha256=hashlib.sha256(elf).hexdigest())))
            output=root/'evidence';output.mkdir()
            state={'device':{'device_id':deploy.DEVICE,'project_name':'mosaico_shell',
                'firmware_mode':'normal','boot_id':10,'firmware_sha256':deploy.OLD_CONTAINER,
                'product_contract':'esp-mosaico/v2','recovery_abi':2,'chip_target':'esp32s31',
                'board_id':'esp-mosaico','stale':False,'queue':{'running':[],'queued':[]}},
                'inventory':{'partition_table_sha256':'table','bootloader_sha256':'retained'}}
            if mode=='already-new':state['device']['firmware_sha256']='new'
            calls=[];app_commands=[]
            def cli(label,*args,**kwargs):
                calls.append(args[0])
                if args[0]=='list':return {'devices':[{'device_id':deploy.DEVICE,'present':True}]}
                if args[0]=='device-status':
                    value=copy.deepcopy(state)
                    if mode=='wrong-device' and label=='before':value['device']['device_id']='other'
                    if mode=='boot-change' and label=='after':value['device']['boot_id']=99
                    return value
                if args[0]=='system-update':
                    if mode=='unknown':raise TimeoutError('unknown write result')
                    state['device'].update(boot_id=11,firmware_sha256='new')
                    return {'operation':{'operation':{'status':'succeeded','result':{'healthy':True}}}}
                if args[0]=='screenshot':
                    (output/'home-with-mirror.png').write_bytes(b'\x89PNG\r\n\x1a\n'+bytes(8)+(480).to_bytes(4,'big')*2)
                    return {'device':state['device']}
                return {}
            class FakeClient:
                first=True
                def execute(self,payload):
                    op=payload[0];app_commands.append(op)
                    if op==5 and self.first:
                        self.first=False
                        if mode in ('existing','keep-existing'):return 0,1
                        raise DeviceResultError(1)
                    if mode=='upload-unknown' and op==2:raise TimeoutError('unknown chunk')
                    return (52 if op==2 else 0),1
            with patch.object(deploy,'ROOT',root),patch.object(deploy,'descriptor',return_value=('new','table')), \
                 patch.object(deploy.Client,'connect',return_value=FakeClient()), \
                 patch.object(deploy.time,'sleep'),patch.object(sys,'stdout',io.StringIO()):
                if mode in ('normal','already-new','keep-existing'):
                    result=deploy.run(cli,output,keep_existing=mode=='keep-existing')
                    self.assertTrue(result['mirror_installed'])
                    self.assertFalse(result['phone_stream_tested'])
                    self.assertEqual(calls.count('system-update'),0 if mode=='already-new' else 1)
                    self.assertEqual(app_commands,[5,5] if mode=='keep-existing' else [5,1,2,3,4,5])
                else:
                    with self.assertRaises((RuntimeError,TimeoutError)):deploy.run(cli,output)
                    if mode=='wrong-device':self.assertNotIn('system-update',calls)
                    else:self.assertEqual(calls.count('system-update'),1)
                    if mode=='unknown':self.assertEqual(app_commands,[])
                    if mode=='upload-unknown':self.assertNotIn(3,app_commands);self.assertNotIn(4,app_commands)
                    if mode=='existing':self.assertEqual(app_commands,[5])
            self.assertNotIn('recover',calls)

    def test_normal(self):self.exercise('normal')
    def test_updated_host_resumes_without_reflash(self):self.exercise('already-new')
    def test_unknown_host_write_stops(self):self.exercise('unknown')
    def test_unknown_upload_stops(self):self.exercise('upload-unknown')
    def test_wrong_board_stops(self):self.exercise('wrong-device')
    def test_existing_app_not_overwritten(self):self.exercise('existing')
    def test_reboot_during_install_stops(self):self.exercise('boot-change')
    def test_host_repair_never_reinstalls_existing_app(self):self.exercise('keep-existing')

    def test_automatic_start_reports_real_worker_result(self):
        for failed in (False,True):
            opened=False
            calls=[]
            def cli(label,*args):
                nonlocal opened
                calls.append(args)
                if args[2]=='3':
                    opened=True;raw=b'DPA1'
                else:
                    raw=deploy.DESKTOP_STATUS.pack(b'DPS1',0 if not opened or failed else 2,
                        1 if opened and failed else 0,-1 if opened and failed else 0,1,1,45000,
                        0x101 if opened and failed else 0,int(opened))
                return {'response':{'payload_base64':base64.b64encode(raw).decode()}}
            with patch.object(deploy.time,'sleep'),patch.object(deploy.time,'monotonic',side_effect=range(0,100)):
                if failed:
                    with self.assertRaisesRegex(RuntimeError,'启动失败'):deploy.verify_start(cli)
                else:self.assertEqual(deploy.verify_start(cli)['page'],2)
            self.assertEqual(sum(args[2]=='3' for args in calls),1)

    def test_return_home_waits_for_actual_stop(self):
        calls=[]
        pages=iter([2,3,0])
        def cli(label,*args):
            calls.append(args)
            raw=b'DPA1' if args[2]=='3' else deploy.DESKTOP_STATUS.pack(
                b'DPS1',next(pages),0,0,1,1,100000,0,1)
            return {'response':{'payload_base64':base64.b64encode(raw).decode()}}
        with patch.object(deploy.time,'sleep'):
            deploy.return_to_desktop(cli)
        self.assertEqual(sum(args[2]=='3' for args in calls),1)
        self.assertEqual(next(a for a in calls if a[2]=='3')[-1],'02')

    def test_return_home_unknown_ack_stops_without_retry(self):
        calls=[]
        def cli(label,*args):
            calls.append(args)
            raw=b'????' if args[2]=='3' else deploy.DESKTOP_STATUS.pack(b'DPS1',2,0,0,1,1,100000,0,1)
            return {'response':{'payload_base64':base64.b64encode(raw).decode()}}
        with self.assertRaisesRegex(RuntimeError,'退出结果未知'):
            deploy.return_to_desktop(cli)
        self.assertEqual(sum(args[2]=='3' for args in calls),1)

    def test_gravity_sensor_readback_does_not_claim_physical_rotation(self):
        import struct
        calls=[]
        def cli(label,*args):
            calls.append(args)
            raw=struct.pack('<4sIIIifff',b'ORI1',1,90,90,0,1,0,0)
            return {'response':{'payload_base64':base64.b64encode(raw).decode()}}
        value=deploy.verify_orientation(cli)
        self.assertEqual(value['degrees'],90)
        self.assertFalse(value['physical_rotation_verified'])
        self.assertEqual(calls,[('rpc','0x4d41','5')])

    def test_gravity_disabled_and_bad_protocol_stop(self):
        import struct
        for raw in (struct.pack('<4sIIIifff',b'ORI1',0,0,0,-1,0,0,0), b'bad'):
            def cli(*args): return {'response':{'payload_base64':base64.b64encode(raw).decode()}}
            with self.assertRaises(RuntimeError): deploy.verify_orientation(cli)


if __name__=='__main__':unittest.main()
