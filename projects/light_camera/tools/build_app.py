#!/usr/bin/env python3
"""Build the independent PIC ELF. Never builds/flashes standalone firmware."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
from prepare_ui import compile_scene

APP=Path(__file__).resolve().parents[1]
ROOT=APP.parents[1]
PIN='7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe'
p=argparse.ArgumentParser();p.add_argument('--version',type=int,default=1)
p.add_argument('--output',type=Path,default=APP/'dist');args=p.parse_args()
if not 1<=args.version<=4294967295: p.error('version must be 1..4294967295')
idf=Path(os.environ.get('IDF_PATH',ROOT/'.camera-tools/esp-idf-7b9cc1ac'))
if subprocess.check_output(['git','-C',str(idf),'rev-parse','HEAD'],text=True).strip()!=PIN:
    raise SystemExit('ESP-IDF must match '+PIN)
compiler=os.environ.get('CC') or shutil.which('riscv32-esp-elf-gcc')
if not compiler:
    paths=list((ROOT/'.tools/espressif/tools/riscv32-esp-elf').glob('*/riscv32-esp-elf/bin/riscv32-esp-elf-gcc'))
    if len(paths)!=1: raise SystemExit('Activate the pinned ESP-IDF environment first')
    compiler=str(paths[0])
out=args.output.resolve()/str(args.version)
if (out/'manifest.json').exists(): raise SystemExit('Published version exists; choose a new --version')
out.mkdir(parents=True,exist_ok=True);elf=out/'app.elf'
ui=out/'build-ui'
compile_scene(ui)
subprocess.run([compiler,'-mno-cm-popret','-mabi=ilp32f',
    '-march=rv32imafcb_zicsr_zifencei_zcb_zcmp_zcmt_xesploop_xespv','-mtune=esp32s31',
    '-std=c11','-Os','-Wall','-Wextra','-Werror','-fPIC','-shared','-nostdlib','-nostartfiles',
    '-fno-builtin','-fno-tree-loop-distribute-patterns','-Wl,-e,app_main','-Wl,--hash-style=sysv','-Wl,--no-undefined',
    '-I'+str(ROOT/'development/app-container/sdk'),'-I'+str(APP/'components/app_camera/include'),
    '-I'+str(ui),'-DAPP_VERSION='+str(args.version),str(APP/'main/container_main.c'),
    str(ui/'camera_ui_bundle.c'),str(APP/'components/app_camera/app_camera_ui.c'),
    str(APP/'components/app_camera/app_camera.c'),str(APP/'components/app_camera/camera_filter.c'),
    '-o',str(elf)],check=True)
raw=elf.read_bytes()
if raw[:6]!=b'\x7fELF\x01\x01' or int.from_bytes(raw[18:20],'little')!=243:
    raise SystemExit('Invalid ELF target')
if not 52<=len(raw)<=4194304: raise SystemExit('Invalid ELF package size')
manifest=dict(schema=1,app_id='light_camera',version=args.version,abi=2,target='esp32s31',
              executable='app.elf',size=len(raw),sha256=hashlib.sha256(raw).hexdigest())
(out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print(json.dumps({'package':str(out),'bytes':len(raw),'sha256':manifest['sha256']},indent=2))
