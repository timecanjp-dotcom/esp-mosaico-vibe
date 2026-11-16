#!/usr/bin/env python3
"""Supplementary object check with a known S31 compilation database.
This does not generate a firmware, perform a full link or replace an IDF build.
"""
import argparse
import json
from pathlib import Path
import shlex
import subprocess

ROOT=Path(__file__).resolve().parents[3]
p=argparse.ArgumentParser();p.add_argument('--compile-commands',type=Path,required=True);args=p.parse_args()
entries=json.loads(args.compile_commands.read_text())
fallback=next(e for e in entries if e['file'].endswith('/app_platform/platform_network.c'))
sources=[
    'app_platform/platform_photo_share.c','app_platform/app_platform.c',
    'app_platform/platform_network.c','app_platform/platform_camera.c',
    'app_desktop/app_desktop.c','app_shell/app_shell.c',
    'app_connectivity/app_connectivity.c','app_connectivity/connection_http.c',
    'app_photo_share/photo_share.c','app_photo_share/photo_qr.c','app_photo_share/third_party/qrcodegen.c']
out=ROOT/'projects/light_camera/.codex-runs/target-share';out.mkdir(parents=True,exist_ok=True)
for name in sources:
    source=ROOT/'projects/mosaico_shell/components'/name
    entry=next((e for e in entries if e['file'].endswith('/components/'+name)),fallback)
    old_root=str(Path(entry['file']).parents[4])
    # qrcodegen and other new sources use platform_network's actual S31 flags.
    compiler=shlex.split(entry['command']);command=[];skip=False
    for token in compiler:
        if skip:skip=False;continue
        if token in ('-o','-MF','-MT'):skip=True;continue
        if token==entry['file'] or token=='-c':continue
        if token.startswith('-I'+old_root):
            candidate=token.replace(old_root,str(ROOT),1)
            if Path(candidate[2:]).exists():token=candidate
        command.append(token)
    command.insert(1,'-I'+str(ROOT/'projects/light_camera/build-sim/camera_backend_assets'))
    for component in (ROOT/'projects/mosaico_shell/components').iterdir():
        for folder in ('include','private'):
            if (component/folder).is_dir():command.append('-I'+str(component/folder))
    for inc in (ROOT/'projects/mosaico_shell/managed_components').glob('*/include'):
        command.append('-I'+str(inc))
    for inc in (ROOT/'submodule/esp-mosaico-bsp/components').glob('*/include'):
        command.append('-I'+str(inc))
    for folder in [ROOT/'projects/light_camera/build-sim/camera_backend_assets',
                   ROOT/'projects/mosaico_shell/components/app_photo_share/third_party',
                   ROOT/'submodule/esp-mosaico-bsp/components/mosaico_module_camera/include',
                   ROOT/'projects/mosaico_shell/managed_components/espressif__esp_video/include']:
        command.append('-I'+str(folder))
    result=subprocess.run(command+['-Werror','-c',str(source),'-o',str(out/(source.stem+'.o'))],
                          cwd=entry['directory'],capture_output=True,text=True)
    (out/(source.stem+'.log')).write_text(result.stdout+result.stderr)
    print(source.name+(': OK' if not result.returncode else ': FAILED\n'+result.stderr[:4000]))
    if result.returncode:raise SystemExit(result.returncode)
print('Application objects compiled; full firmware link remains a separate check.')
