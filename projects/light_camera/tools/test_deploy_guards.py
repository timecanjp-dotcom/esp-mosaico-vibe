#!/usr/bin/env python3
"""Fault-injection checks for deployment ordering; no Gateway/device calls."""
import copy
import importlib.util
from pathlib import Path
import unittest

spec=importlib.util.spec_from_file_location('camera_deploy',Path(__file__).with_name('deploy_camera_macos.py'))
d=importlib.util.module_from_spec(spec);spec.loader.exec_module(d)

class Fixture:
    def __init__(self,current=False):
        self.plan={'device_id':d.DEVICE,'partition':d.TABLE,'firmware':'a'*64}
        self.state={'device':{'device_id':d.DEVICE,'chip_target':'esp32s31','board_id':'esp-mosaico',
            'project_name':'mosaico_shell','product_contract':'esp-mosaico/v2','recovery_abi':2,
            'firmware_mode':'normal','stale':False,'boot_id':'1','firmware_sha256':'a'*64 if current else 'b'*64,
            'queue':{'running':[],'queued':[]}},'inventory':{'partition_table_sha256':d.TABLE,'bootloader_sha256':'c'*64}}
        self.events=[];self.active=3 if current else None;self.healthy=True;self.new_boot=True;self.change_wifi=False
        fixture=self
        class Client:
            @staticmethod
            def connect(cli):return Client()
            def execute(self,wire):
                if fixture.active is None:raise d.DeviceResultError(1)
                return 0,fixture.active
        d.Client=Client
        d.return_to_desktop=lambda cli:self.events.append('home')
        d.mirror_version=lambda cli:1
        d.connection_state=lambda cli,label:{'wifi_enabled':True,'wifi_configured':not(self.change_wifi and label.endswith('after'))}
    def cli(self,label,*args,**kwargs):
        self.events.append(label)
        if label=='host-update':
            if self.healthy:
                self.state['device']['firmware_sha256']=self.plan['firmware']
                if self.new_boot:self.state['device']['boot_id']='2'
            return {'operation':{'status':'succeeded' if self.healthy else 'outcome_unknown','result':{'healthy':self.healthy}}}
        return copy.deepcopy(self.state)
    def install(self,boot,firmware):
        assert boot==self.state['device']['boot_id'] and firmware==self.plan['firmware']
        self.events.append('install');self.active=3

class DeploymentChecks(unittest.TestCase):
    def test_identity_layout_and_busy_refuse_before_write(self):
        for field,value in [('device_id','0'*32),('stale',True),('queue',{'running':['other'],'queued':[]})]:
            f=Fixture();f.state['device'][field]=value
            with self.assertRaises(RuntimeError):d.deploy(f.cli,f.plan,f.install)
            self.assertEqual(f.events,['before'])
        f=Fixture();f.state['inventory']['partition_table_sha256']='d'*64
        with self.assertRaises(RuntimeError):d.deploy(f.cli,f.plan,f.install)
        self.assertEqual(f.events,['before'])
    def test_update_then_install(self):
        f=Fixture();result=d.deploy(f.cli,f.plan,f.install)
        self.assertEqual(result['camera_version'],3);self.assertEqual(result['mirror_version'],1)
        self.assertLess(f.events.index('before-crash'),f.events.index('host-update'))
        self.assertLess(f.events.index('host-after'),f.events.index('install'))
        self.assertFalse(result['real_photo_tested'])
    def test_unknown_update_never_installs_or_retries(self):
        f=Fixture();f.healthy=False
        with self.assertRaises(RuntimeError):d.deploy(f.cli,f.plan,f.install)
        self.assertNotIn('install',f.events);self.assertEqual(f.events.count('host-update'),1)
    def test_new_boot_and_wifi_must_be_preserved(self):
        for fault in ['new_boot','change_wifi']:
            f=Fixture();setattr(f,fault,False if fault=='new_boot' else True)
            with self.assertRaises(RuntimeError):d.deploy(f.cli,f.plan,f.install)
            self.assertNotIn('install',f.events)
    def test_already_deployed_skips_writes(self):
        f=Fixture(current=True);result=d.deploy(f.cli,f.plan,f.install)
        self.assertNotIn('host-update',f.events);self.assertNotIn('install',f.events)
        self.assertEqual(result['boot_id'],'1')

if __name__=='__main__':unittest.main()
