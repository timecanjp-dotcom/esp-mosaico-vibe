#!/usr/bin/env python3
"""Isolated compile/link measurement, never a release build or device install.
Uses current generated S31 commands and archives; writes only .codex-runs.
The real CMake build must independently confirm any selected configuration.
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess

ROOT=Path(__file__).resolve().parents[3]
BUILD=ROOT/'projects/mosaico_shell/build'
OUT=ROOT/'projects/light_camera/.codex-runs/size-probe'
OUT.mkdir(parents=True,exist_ok=True)
# Control/protocol/storage components. Display, JPEG/camera pixel processing,
# HTTP frame ingress, lwIP, hardware DMA and GSP core retain existing flags.
COMPONENTS=set((ROOT/'projects/mosaico_shell/cmake/compact_components.txt').read_text().splitlines())
entries=json.loads((BUILD/'compile_commands.json').read_text())
ninja=ROOT/'.tools/host-python/bin/ninja'
original=subprocess.check_output([str(ninja),'-t','commands','mosaico_shell.elf'],cwd=BUILD,text=True).splitlines()[-1]
link=shlex.split(original);link=link[2:link.index('&&',2)]
compiler=Path(link[0]);ar=compiler.with_name(compiler.name.replace('-g++','-ar'))
work=[]
for entry in entries:
    match=re.search(r' -o (esp-idf/([^/]+)/\S+)',entry['command'])
    if not match or match.group(2) not in COMPONENTS or Path(entry['file']).suffix not in ('.c','.cpp'):continue
    component=match.group(2)
    tokens=shlex.split(entry['command'])
    if Path(tokens[0]).name=='esp-idf-configdep':tokens=tokens[1:]
    target=OUT/'objects'/component/Path(match.group(1)).name
    target.parent.mkdir(parents=True,exist_ok=True)
    command=[];skip=False
    for token in tokens:
        if skip:skip=False;continue
        if token in ('-o','-MF','-MT','-MQ'):skip=True;continue
        if token in ('-MD','-MMD'):continue
        command.append(token)
    command+=['-Os','-o',str(target)]
    work.append((component,target,command,entry['directory']))

def compile_one(item):
    component,target,command,cwd=item
    done=subprocess.run(command,cwd=cwd,capture_output=True,text=True)
    target.with_suffix('.log').write_text(done.stdout+done.stderr)
    if done.returncode:raise RuntimeError(str(target)+'\n'+done.stderr[-1600:])
    return component,target
print(f'Compiling {len(work)} isolated objects for size comparison.',flush=True)
with ThreadPoolExecutor(max_workers=4) as executor:compiled=list(executor.map(compile_one,work))
replacements={}
for component in sorted({c for c,_ in compiled}):
    source=next((BUILD/'esp-idf'/component).glob('*.a'))
    target=OUT/'archives'/component/source.name;target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(source,target)
    objects=[str(p) for c,p in compiled if c==component]
    subprocess.run([str(ar),'rcs',str(target)]+objects,check=True,capture_output=True)
    replacements[str(source.relative_to(BUILD))]=str(target)
    replacements[str(source)]=str(target)
args=[]
for token in link:
    if token=='-Wl,-u,gsp_codec_jpeg_provider':continue
    if token.startswith('-Wl,--Map='):token='-Wl,--Map='+str(OUT/'compact.elf.map')
    elif token=='mosaico_shell.elf':token=str(OUT/'compact.elf')
    else:token=replacements.get(token,token)
    args.append(token)
linked=subprocess.run(args,cwd=BUILD,capture_output=True,text=True)
(OUT/'compact-link.log').write_text(linked.stdout+linked.stderr)
if linked.returncode:raise SystemExit(linked.stderr[-2000:])
commands=subprocess.check_output([str(ninja),'-t','commands'],cwd=BUILD,text=True).splitlines()
image=next(line for line in commands if 'elf2image' in line and 'mosaico_shell.elf' in line)
args=shlex.split(image);args=args[3:args.index('&&',3)]
args=[str(OUT/'compact.elf') if x==str(BUILD/'mosaico_shell.elf') else str(OUT/'compact.bin') if x==str(BUILD/'mosaico_shell.bin') else x for x in args]
result=subprocess.run(args,cwd=BUILD,capture_output=True,text=True)
(OUT/'compact-image.log').write_text(result.stdout+result.stderr)
if result.returncode:raise SystemExit(result.stderr[-2000:])
size=(OUT/'compact.bin').stat().st_size
report={'measurement_only':True,'baseline_bytes':(BUILD/'mosaico_shell.bin').stat().st_size,
        'compact_bytes':size,'partition_bytes':4194304,'headroom_bytes':4194304-size,
        'components':sorted(COMPONENTS),'objects_recompiled':len(compiled),
        'sha256':hashlib.sha256((OUT/'compact.bin').read_bytes()).hexdigest()}
(OUT/'result.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
