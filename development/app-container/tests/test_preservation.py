from pathlib import Path
import hashlib, json, shutil, sys, tempfile, unittest
from unittest.mock import patch
from collections import namedtuple
HERE=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(HERE/'tools'))
from package_store import Store

def hashes(root):
    return {str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob('*') if p.is_file()}

class Preservation(unittest.TestCase):
    def test_upgrade_preserves_other_apps_and_data(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory); store=Store(root/'apps')
            container=root/'container.bin'; container.write_bytes(b'resident-container')
            store.install(HERE/'out/probe_a/1');store.install(HERE/'out/probe_b/1')
            (root/'apps/probe_a/data/user.txt').write_text('A data')
            (root/'apps/probe_b/data/user.txt').write_text('B data')
            before=hashes(root)
            store.install(HERE/'out/probe_a/2')
            after=hashes(root)
            for key,value in before.items():
                if key != 'apps/probe_a/active.json': self.assertEqual(after[key],value,key)
            self.assertEqual(json.loads((root/'apps/probe_a/active.json').read_text())['version'],2)
            self.assertEqual(json.loads((root/'apps/probe_b/active.json').read_text())['version'],1)
    def test_invalid_package_does_not_change_installed_apps(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);store=Store(root/'apps');store.install(HERE/'out/probe_a/1')
            before=hashes(root/'apps');bad=root/'bad';shutil.copytree(HERE/'out/probe_b/1',bad)
            (bad/'app.elf').write_bytes(b'invalid')
            with self.assertRaises(ValueError):store.install(bad)
            self.assertEqual(before,hashes(root/'apps'))
    def test_duplicate_version_cannot_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            store=Store(directory);store.install(HERE/'out/probe_a/1');before=hashes(Path(directory))
            with self.assertRaises(FileExistsError):store.install(HERE/'out/probe_a/1')
            self.assertEqual(before,hashes(Path(directory)))
    def test_stage_keeps_active_version_until_explicit_switch(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);store=Store(root)
            store.install(HERE/'out/probe_a/1');store.install(HERE/'out/probe_b/1')
            (root/'probe_a/data/user.txt').write_text('keep my data')
            before=hashes(root)
            store.stage(HERE/'out/probe_a/2')
            for key,value in before.items():self.assertEqual(hashes(root)[key],value,key)
            store.activate('probe_a',2)
            store.activate('probe_a',1)
            self.assertEqual(before['probe_a/data/user.txt'],hashes(root)['probe_a/data/user.txt'])
            self.assertEqual(json.loads((root/'probe_a/active.json').read_text())['version'],1)
    def test_full_storage_does_not_delete_any_app(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);store=Store(root);store.install(HERE/'out/probe_a/1')
            before=hashes(root)
            Usage=namedtuple('Usage','total used free')
            with patch('package_store.shutil.disk_usage',return_value=Usage(100,100,0)):
                with self.assertRaises(OSError):store.stage(HERE/'out/probe_b/1')
            self.assertEqual(before,hashes(root))
    def test_failed_activation_preserves_old_pointer_and_both_versions(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);store=Store(root);store.install(HERE/'out/probe_a/1')
            store.stage(HERE/'out/probe_a/2');before=hashes(root)
            with patch('package_store.os.replace',side_effect=OSError('simulated commit failure')):
                with self.assertRaises(OSError):store.activate('probe_a',2)
            self.assertEqual(before,hashes(root))
    def test_corrupted_staged_version_cannot_be_activated(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);store=Store(root);store.install(HERE/'out/probe_a/1')
            store.stage(HERE/'out/probe_a/2')
            (root/'probe_a/versions/2/app.elf').write_bytes(b'damaged')
            before=hashes(root)
            with self.assertRaises(ValueError):store.activate('probe_a',2)
            self.assertEqual(before,hashes(root))
if __name__=='__main__':unittest.main()
