"""Production streaming receiver + store transactions under ASan/UBSan; no USB."""
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import tempfile
import zlib
from prepare_device_package import encode_metadata

HERE = Path(__file__).resolve().parents[1]
COMPONENTS = HERE.parents[1] / 'projects/mosaico_shell/components'
STORE = COMPONENTS / 'app_store'
TRANSFER = COMPONENTS / 'app_transfer'
U32 = struct.Struct('<I')


def snapshot(root):
    return {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob('*') if p.is_file()}


def run_tests():
    package = HERE / 'out/lifecycle_probe/1'
    template = json.loads((package / 'manifest.json').read_text())
    elf = (package / 'app.elf').read_bytes()

    def begin(token, version=1, app='mirror', metadata=None):
        metadata = metadata or encode_metadata(dict(template, app_id=app, version=version), elf)
        return b'\x01' + U32.pack(token) + metadata

    def chunks(token, content=elf):
        return [b'\x02' + struct.pack('<II', token, offset) + content[offset:offset+512]
                for offset in range(0, len(content), 512)]

    def finish(token):
        return b'\x03' + U32.pack(token)

    def activate(version, app='mirror'):
        return b'\x04' + app.encode().ljust(49, b'\0') + U32.pack(version)

    query = b'\x05' + b'mirror'.ljust(49, b'\0')
    with tempfile.TemporaryDirectory() as directory:
        base = Path(directory)
        binary = base / 'transfer-test'
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-Wno-deprecated-declarations', '-fsanitize=address,undefined',
                        '-I', str(STORE / 'include'), '-I', str(STORE / 'private'),
                        '-I', str(TRANSFER / 'include'), str(STORE / 'app_store.c'),
                        str(STORE / 'app_store_transaction.c'), str(STORE / 'app_store_uninstall.c'), str(TRANSFER / 'app_transfer.c'),
                        str(HERE / 'tests/store_hash_macos.c'),
                        str(HERE / 'tests/test_transfer.c'), '-o', str(binary)], check=True)

        def run(root, messages, expected):
            framed = b''.join(U32.pack(len(p)) + p for p in messages)
            result = subprocess.run([str(binary), str(root)], input=framed,
                                    stdout=subprocess.PIPE, check=True).stdout
            assert len(result) == len(expected)*12
            replies = list(struct.iter_unpack('<iII', result))
            assert [p[0] for p in replies] == expected, replies
            return replies

        root = base / 'normal'
        data = root / 'mirror/data'
        data.mkdir(parents=True)
        (data / 'settings').write_bytes(b'keep this')
        (root / 'container').write_bytes(b'keep container')
        before = snapshot(root)
        upload = [begin(11), *chunks(11), finish(11)]
        # Publication is separate from activation; replayed chunks cannot append twice.
        messages = [query, *upload, query, activate(1), query]
        replies = run(root, messages, [1] + [0]*len(upload) + [1, 0, 0])
        assert replies[-1][2] == 1
        assert all(snapshot(root)[key] == value for key, value in before.items())
        baseline = snapshot(root)
        upload2 = [begin(12, 2), *chunks(12), finish(12), activate(2), query, activate(1)]
        replies = run(root, upload2, [0]*len(upload2))
        assert replies[-2][2] == 2 and replies[-1][2] == 1
        assert all(snapshot(root)[key] == value for key, value in baseline.items())

        # Interrupted upload survives process/owner restart; no automatic reuse/deletion.
        partial = [begin(13, 3), chunks(13)[0], b'', begin(13, 3), finish(13), query]
        run(root, partial, [0, 0, -3, -5, 0])
        assert (root / '.incoming-0000000d/app.elf').read_bytes() == elf[:512]
        preserved = snapshot(root)
        # Out-of-order, wrong token, duplicate chunk, premature finish and oversize.
        invalid = [begin(14, 4), begin(15, 5), finish(14), chunks(15)[0],
                   b'\x02'+struct.pack('<II', 14, 1)+b'x', chunks(14)[0], chunks(14)[0],
                   activate(2), b'\x06'+U32.pack(14), activate(1),
                   b'\xff', b'x'*522]
        run(root, invalid, [0, -4, -1, -5, -1, 0, -1, -4, 0, 0, -1, -1])
        assert all(snapshot(root)[key] == value for key, value in preserved.items())

        # A syntactically valid header with a wrong SHA cannot become published/active.
        bad = bytearray(encode_metadata(dict(template, app_id='mirror', version=6), elf))
        bad[24] ^= 1
        bad[-4:] = U32.pack(zlib.crc32(bad[:-4]))
        corrupt = [begin(16, metadata=bytes(bad)), *chunks(16), finish(16), activate(6), query]
        run(root, corrupt, [0]*(len(corrupt)-3)+[-1, -1, 0])
        assert not (root / 'mirror/versions/6').exists()
        assert all(snapshot(root)[key] == value for key, value in preserved.items())

        # Malformed metadata rejected before mkdir (including path traversal).
        before = snapshot(root)
        invalid_headers = []
        original = begin(17)
        for offset in [5, 13, 25, 61, 110, 113]:
            header = bytearray(original)
            header[offset] ^= 0x80
            invalid_headers.append(bytes(header))
        run(root, invalid_headers, [-1]*len(invalid_headers))
        assert before == snapshot(root)
        remove = b'\x07'+b'mirror'.ljust(49,b'\0')
        run(root,[remove+b'\x02',begin(18,8),remove+b'\0',b'\x06'+U32.pack(18),
                  remove+b'\0',query],[-1,0,-4,0,0,1])
        assert not (root/'mirror/versions').exists()
        assert (data/'settings').read_bytes()==b'keep this'
        reinstall=[begin(19),*chunks(19),finish(19),activate(1),query]
        run(root,reinstall,[0]*len(reinstall))
        run(root,[remove+b'\x01',query],[0,1])
        assert not data.exists()
        assert (root/'container').read_bytes()==b'keep container'
        print('Streaming install: upload/publish/activate/rollback, restart retention, '
              'offset/token/size/CRC/SHA rejection passed with ASan/UBSan')


if __name__ == '__main__':
    run_tests()
