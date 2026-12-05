"""Prepare ABI 2 device metadata; does not connect to or install on a board."""
from pathlib import Path
import hashlib,json,re,shutil,struct,zlib

def encode_metadata(manifest,elf):
    app=manifest.get('app_id');version=manifest.get('version')
    if not isinstance(app,str) or not re.fullmatch(r'[a-z][a-z0-9_]{0,47}',app):raise ValueError('invalid app id')
    if type(version) is not int or not 1<=version<=0xffffffff:raise ValueError('invalid version')
    if manifest.get('schema')!=1 or type(manifest.get('abi')) is not int or manifest['abi']!=2 or manifest.get('target')!='esp32s31':raise ValueError('unsupported ABI/target')
    if manifest.get('executable')!='app.elf' or not 52<=len(elf)<=4*1024*1024 or manifest.get('size')!=len(elf):raise ValueError('invalid ELF size')
    if elf[:6]!=b'\x7fELF\x01\x01' or int.from_bytes(elf[18:20],'little')!=243:raise ValueError('wrong ELF architecture')
    digest=hashlib.sha256(elf).digest()
    if digest.hex()!=manifest.get('sha256'):raise ValueError('ELF checksum mismatch')
    payload=(b'MSAPP002'+struct.pack('<IIII',2,version,len(elf),32)+digest+
             app.encode().ljust(49,b'\0')+bytes(3))
    assert len(payload)==108
    return payload+struct.pack('<I',zlib.crc32(payload))

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser();parser.add_argument('source',type=Path);parser.add_argument('output',type=Path)
    args=parser.parse_args();manifest=json.loads((args.source/'manifest.json').read_text());elf=(args.source/'app.elf').read_bytes()
    metadata=encode_metadata(manifest,elf)
    args.output.mkdir(parents=True,exist_ok=False)
    (args.output/'manifest.bin').write_bytes(metadata);(args.output/'app.elf').write_bytes(elf)
    print(f'Prepared {manifest["app_id"]} v{manifest["version"]}; nothing installed')
