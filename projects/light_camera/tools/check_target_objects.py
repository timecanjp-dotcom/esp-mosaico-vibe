#!/usr/bin/env python3
"""Check real application objects using the current CMake compilation database.
No supplemental include paths: missing declared component dependencies must fail.
This does not generate firmware or replace a full IDF build/link/size check.
"""
import argparse
import json
from pathlib import Path
import shlex
import subprocess

ROOT=Path(__file__).resolve().parents[3]
p=argparse.ArgumentParser();p.add_argument('--compile-commands',type=Path,required=True);args=p.parse_args()
entries=json.loads(args.compile_commands.read_text())
by_file={Path(e['file']).resolve():e for e in entries}
sources=[
    'app_platform/platform_photo_share.c','app_platform/app_platform.c',
    'app_platform/platform_network.c','app_platform/platform_camera.c',
    'app_desktop/app_desktop.c','app_shell/app_shell.c',
    'app_connectivity/app_connectivity.c','app_connectivity/connection_http.c',
    'app_photo_share/photo_share.c','app_photo_share/photo_qr.c','app_photo_share/third_party/qrcodegen.c']
out=ROOT/'projects/light_camera/.codex-runs/target-share';out.mkdir(parents=True,exist_ok=True)
source_paths=[(ROOT/'projects/mosaico_shell/components'/name).resolve() for name in sources]
source_paths.append((ROOT/'submodule/esp-mosaico-bsp/components/mosaico_module_camera/mosaico_camera.c').resolve())
for source in source_paths:
    entry=by_file.get(source)
    if not entry:
        raise SystemExit(f'Configure this project first; no current compilation command for {source}')
    tokens=entry.get('arguments') or shlex.split(entry['command'])
    if Path(tokens[0]).name=='esp-idf-configdep':tokens=tokens[1:]
    command=[];skip=False
    for token in tokens:
        if skip:skip=False;continue
        if token in ('-o','-MF','-MT','-MQ'):skip=True;continue
        if token==entry['file'] or token in ('-c','-MD','-MMD'):continue
        command.append(token)
    result=subprocess.run(command+['-Werror','-c',str(source),'-o',str(out/(source.stem+'.o'))],
                          cwd=entry['directory'],capture_output=True,text=True)
    (out/(source.stem+'.log')).write_text(result.stdout+result.stderr)
    print(source.name+(': OK' if not result.returncode else ': FAILED\n'+result.stderr[:4000]))
    if result.returncode:raise SystemExit(result.returncode)
print('Application objects compiled with declared CMake includes; full link remains separate.')
