"""Exercise production device transactions and injected I/O failures, no device access."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import tempfile
from prepare_device_package import encode_metadata

HERE = Path(__file__).resolve().parents[1]
STORE = HERE.parents[1] / 'projects/mosaico_shell/components/app_store'


def snapshot(folder):
    return {str(p.relative_to(folder)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in folder.rglob('*') if p.is_file()}


with tempfile.TemporaryDirectory() as temporary:
    base = Path(temporary)
    binary = base / 'transaction-test'
    # macOS ld supports -interpose rather than GNU --wrap; generate a translation
    # unit which renames only production POSIX calls, retaining real calls in tests.
    wrapped = base / 'transaction.c'
    wrapped.write_text('#define write test_write\n#define fsync test_fsync\n'
                       '#define rename test_rename\n' +
                       (STORE / 'app_store_transaction.c').read_text())
    harness = base / 'harness.c'
    harness.write_text((HERE / 'tests/test_store_transaction.c').read_text()
                       .replace('__real_write', 'write').replace('__real_fsync', 'fsync')
                       .replace('__real_rename', 'rename').replace('__wrap_write', 'test_write')
                       .replace('__wrap_fsync', 'test_fsync').replace('__wrap_rename', 'test_rename')
                       .replace('#include <sys/types.h>', '#include <sys/types.h>\n#include <unistd.h>\n#include <stdio.h>'))
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-Wno-deprecated-declarations', '-fsanitize=address,undefined',
                    '-I', str(STORE / 'include'), '-I', str(STORE / 'private'),
                    str(STORE / 'app_store.c'), str(wrapped), str(harness),
                    str(HERE / 'tests/store_hash_macos.c'), '-o', str(binary)], check=True)
    template = json.loads((HERE / 'out/lifecycle_probe/1/manifest.json').read_text())
    elf = (HERE / 'out/lifecycle_probe/1/app.elf').read_bytes()

    def package(app, version):
        folder = base / f'{app}-{version}'
        folder.mkdir()
        manifest = dict(template, app_id=app, version=version)
        (folder / 'manifest.bin').write_bytes(encode_metadata(manifest, elf))
        (folder / 'app.elf').write_bytes(elf)
        return folder

    a1, a2, b1 = package('app_a', 1), package('app_a', 2), package('app_b', 1)

    def run(root, command, app='app_a', version=1, source=a1, expected=0, fault='none'):
        subprocess.run([str(binary), command, str(root), app, str(version), str(source),
                        str(expected), fault, 'reserved'], check=True)

    def baseline(name):
        root = base / name
        root.mkdir()
        for app, source in [('app_a', a1), ('app_b', b1)]:
            run(root, 'install', app, source=source)
            run(root, 'activate', app)
            data = root / app / 'data'
            data.mkdir()
            (data / 'settings').write_bytes(b'user data retained')
        (root / 'container-sentinel').write_bytes(b'container identity')
        return root

    root = baseline('normal')
    before = snapshot(root)
    run(root, 'install', version=2, source=a2)
    run(root, 'read')  # publish does not activate
    run(root, 'activate', version=2)
    run(root, 'read', version=2)
    run(root, 'install', version=2, source=a2, expected=-3)
    run(root, 'activate', version=1)  # explicit rollback
    run(root, 'read')
    after = snapshot(root)
    assert all(after[key] == value for key, value in before.items())

    cases = 1
    for operation in ['install', 'activate']:
        for fault in ['write', 'partial', 'sync', 'rename']:
            root = baseline(f'{operation}-{fault}')
            if operation == 'activate':
                run(root, 'install', version=2, source=a2)
            before = snapshot(root)
            run(root, operation, version=2, source=a2, expected=-2, fault=fault)
            after = snapshot(root)
            assert all(after[key] == value for key, value in before.items())
            run(root, 'read')
            # Interrupted state must remain untouched, including partial bytes.
            run(root, operation, version=2, source=a2, expected=-3)
            assert snapshot(root) == after
            cases += 1

    root = baseline('damaged')
    run(root, 'install', version=2, source=a2)
    version = root / 'app_a/versions/2/app.elf'
    damaged = bytearray(version.read_bytes()); damaged[-1] ^= 1; version.write_bytes(damaged)
    before = snapshot(root)
    run(root, 'activate', version=2, expected=-1)
    run(root, 'read')
    assert snapshot(root) == before
    run(root, 'install', app='../escape', expected=-1)
    assert not (base / 'escape').exists()
    cases += 1

    root = baseline('prepared')
    source = base / 'prepared-source'
    shutil.copytree(a2, source)
    before = snapshot(root)
    (source / 'app.elf').write_bytes(b'damaged')
    run(root, 'install-prepared', version=2, source=source, expected=-1)
    assert source.is_dir() and snapshot(root) == before
    (source / 'app.elf').write_bytes(elf)
    run(root, 'install-prepared', version=2, source=source, expected=-2, fault='rename')
    assert source.is_dir() and snapshot(root) == before
    run(root, 'install-prepared', version=2, source=source, expected=-2, fault='second-rename')
    assert not source.exists()
    assert snapshot(root / 'app_a/versions/.2.pending') == snapshot(a2)
    run(root, 'read')
    shutil.copytree(a2, source)
    run(root, 'install-prepared', version=2, source=source, expected=-3)
    assert source.is_dir()
    shutil.rmtree(root / 'app_a/versions/.2.pending')
    run(root, 'install-prepared', version=2, source=source, fault='write')
    assert not source.exists() and snapshot(root / 'app_a/versions/2') == snapshot(a2)
    run(root, 'read')
    run(root, 'activate', version=2)
    run(root, 'read', version=2)
    assert all(snapshot(root)[key] == value for key, value in before.items()
               if not key.endswith('/active.bin'))
    cases += 1
    print(f'Device transactions: {cases} scenarios passed with ASan/UBSan; '
          'publish/activate/rollback, short writes, ENOSPC, sync/rename failure, '
          'stale transaction and corruption rejection preserve prior files')
