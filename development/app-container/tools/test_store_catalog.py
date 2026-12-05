"""Native production catalog/codec tests; no board or Flash access."""
from pathlib import Path
import hashlib,json,struct,subprocess,tempfile,zlib
from prepare_device_package import encode_metadata
HERE=Path(__file__).resolve().parents[1];ROOT=HERE.parents[1]
STORE=ROOT/'projects/mosaico_shell/components/app_store'
def checksum(data):return data[:-4]+struct.pack('<I',zlib.crc32(data[:-4]))
with tempfile.TemporaryDirectory() as directory:
    root=Path(directory);binary=root/'catalog-test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-Wno-deprecated-declarations',
        '-fsanitize=address,undefined','-I',str(STORE/'include'),'-I',str(STORE/'private'),
        str(STORE/'app_store.c'),str(HERE/'tests/store_hash_macos.c'),str(HERE/'tests/test_store_catalog.c'),
        '-o',str(binary)],check=True)
    package=HERE/'out/lifecycle_probe/1';manifest=json.loads((package/'manifest.json').read_text());elf=(package/'app.elf').read_bytes()
    metadata=encode_metadata(manifest,elf);app=manifest['app_id']
    for case in ['valid','bad-active','bad-manifest','bad-abi','bad-chip','bad-id','bad-sha','bad-elf','missing','traversal']:
        folder=root/case;version=folder/app/'versions/1';version.mkdir(parents=True)
        active=b'ACT2'+struct.pack('<I',1);active+=struct.pack('<I',zlib.crc32(active))
        meta=bytearray(metadata);content=elf;expected=0
        if case=='bad-active':active=active[:-1]+bytes([active[-1]^1]);expected=-1
        elif case=='bad-manifest':meta[30]^=1;expected=-1
        elif case=='bad-abi':meta[8:12]=struct.pack('<I',3);meta=checksum(meta);expected=-1
        elif case=='bad-chip':meta[20:24]=struct.pack('<I',31);meta=checksum(meta);expected=-1
        elif case=='bad-id':meta[56]=ord('x');meta=checksum(meta);expected=-1
        elif case=='bad-sha':meta[24]^=1;meta=checksum(meta);expected=-1
        elif case=='bad-elf':content=content[:18]+bytes(2)+content[20:];expected=-1
        elif case=='missing':expected=1
        elif case=='traversal':expected=-1
        (version/'manifest.bin').write_bytes(meta);(version/'app.elf').write_bytes(content)
        if case!='missing':(folder/app/'active.bin').write_bytes(active)
        data=folder/app/'data';data.mkdir();(data/'user.txt').write_text('preserve user data')
        before={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in folder.rglob('*') if p.is_file()}
        subprocess.run([str(binary),str(folder),'../other' if case=='traversal' else app,str(expected),'1'],check=True)
        after={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in folder.rglob('*') if p.is_file()}
        assert before==after,'Catalog lookup changed stored files'
    print('Device catalog: 10 native cases passed; CRC/ABI/chip/identity/SHA/ELF checks preserve files')
