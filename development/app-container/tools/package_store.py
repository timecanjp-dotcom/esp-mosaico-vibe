"""Host prototype for immutable app versions and atomic per-app activation.
Not a device installer. Device filesystem and power-loss semantics need testing.
"""
from pathlib import Path
import hashlib, json, os, re, shutil, tempfile

class Store:
    def __init__(self, root):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True)

    def stage(self, package):
        """Publish an immutable version without changing the active app."""
        package = Path(package)
        manifest = json.loads((package/'manifest.json').read_text())
        app = manifest['app_id']; version = manifest['version']
        if not isinstance(app,str) or not re.fullmatch(r'[a-z][a-z0-9_]{0,47}', app):
            raise ValueError('invalid app id')
        if type(version) is not int or version < 1: raise ValueError('invalid version')
        if manifest.get('schema') != 1: raise ValueError('unsupported manifest schema')
        if type(manifest['abi']) is not int or manifest['abi'] not in (1,2) or manifest['target'] != 'esp32s31': raise ValueError('incompatible package')
        if manifest['executable'] != 'app.elf': raise ValueError('unexpected executable')
        elf = (package/'app.elf').read_bytes()
        if not 52 <= len(elf) <= 4*1024*1024: raise ValueError('invalid size')
        if len(elf) != manifest['size'] or hashlib.sha256(elf).hexdigest() != manifest['sha256']:
            raise ValueError('checksum mismatch')
        if elf[:6] != b'\x7fELF\x01\x01' or int.from_bytes(elf[18:20],'little') != 243:
            raise ValueError('wrong executable architecture')
        # Keep old apps and rollback copies. Never make room by deleting them.
        required = len(elf) + len(json.dumps(manifest).encode()) + 64*1024
        if shutil.disk_usage(self.root).free < required:
            raise OSError('insufficient space; installed apps are preserved')
        versions = self.root/app/'versions'; versions.mkdir(parents=True, exist_ok=True)
        target = versions/str(version)
        if target.exists(): raise FileExistsError('version is immutable')
        staging = Path(tempfile.mkdtemp(prefix='.pending-',dir=versions))
        try:
            for name, data in [('app.elf',elf),('manifest.json',json.dumps(manifest).encode())]:
                with (staging/name).open('wb') as f:
                    f.write(data); f.flush(); os.fsync(f.fileno())
            staging.rename(target)
        finally:
            if staging.exists(): shutil.rmtree(staging)
        (self.root/app/'data').mkdir(exist_ok=True)
        return manifest

    def activate(self, app, version):
        """Select a complete validated version; data and other apps are untouched."""
        if not isinstance(app,str) or not re.fullmatch(r'[a-z][a-z0-9_]{0,47}', app):
            raise ValueError('invalid app id')
        if type(version) is not int or version < 1: raise ValueError('invalid version')
        target = self.root/app/'versions'/str(version)
        manifest = json.loads((target/'manifest.json').read_text())
        elf = (target/'app.elf').read_bytes()
        if (manifest.get('app_id') != app or manifest.get('version') != version
                or type(manifest.get('abi')) is not int or manifest.get('abi') not in (1,2)
                or manifest.get('target') != 'esp32s31'
                or manifest.get('size') != len(elf)
                or manifest.get('sha256') != hashlib.sha256(elf).hexdigest()):
            raise ValueError('installed version failed validation')
        # Only this app's active pointer changes; older versions and data survive.
        fd, temporary = tempfile.mkstemp(prefix='.active-',dir=self.root/app)
        try:
            with os.fdopen(fd,'w') as f:
                json.dump({'version':version},f);f.flush();os.fsync(f.fileno())
            os.replace(temporary,self.root/app/'active.json')
        finally:
            if os.path.exists(temporary): os.unlink(temporary)
        return manifest

    def install(self, package):
        """Host convenience path; device launch acceptance must use stage/activate."""
        manifest = self.stage(package)
        return self.activate(manifest['app_id'], manifest['version'])
