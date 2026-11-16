#!/usr/bin/env python3
"""Verify pinned official archives and generate supported local IDF overrides.
Does not patch SDK, alter installed dependencies, install apps or touch devices.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import stat
import zipfile

ROOT=Path(__file__).resolve().parents[3]
parser=argparse.ArgumentParser()
parser.add_argument('--archives',type=Path,default=ROOT/'.camera-deps/archives')
args=parser.parse_args()
records=json.loads((ROOT/'development/dependencies/camera-archives.json').read_text())
managed=ROOT/'projects/mosaico_shell/managed_components'
for record in records:
    namespace,name=record['component'].split('/')
    archive=args.archives/f'{namespace}__{name}-v{record["version"]}.zip'
    if not archive.is_file() or hashlib.sha256(archive.read_bytes()).hexdigest()!=record['sha256']:
        raise SystemExit(f'Missing or mismatched official archive: {archive}; source: {record["source"]}')
    destination=managed/f'{namespace}__{name}'
    if destination.exists():
        manifest=destination/'idf_component.yml'
        if not manifest.is_file():
            raise SystemExit(f'Incomplete component, inspect without overwriting: {destination}')
        match=re.search(r"(?m)^version:\s*[\"\']?([^\"\'\s]+)",manifest.read_text())
        if not match or match.group(1)!=record['version']:
            raise SystemExit(f'Existing component version differs; inspect without overwriting: {destination}')
        continue
    with zipfile.ZipFile(archive) as contents:
        for member in contents.infolist():
            relative=Path(member.filename)
            if (relative.is_absolute() or '..' in relative.parts or relative.parts[0]!=name
                    or stat.S_ISLNK(member.external_attr>>16)):
                raise SystemExit('Unsafe component archive entry')
        for member in contents.infolist():
            output=destination.joinpath(*Path(member.filename).parts[1:])
            if member.is_dir():
                output.mkdir(parents=True,exist_ok=True)
            else:
                output.parent.mkdir(parents=True,exist_ok=True)
                output.write_bytes(contents.read(member))
# Existing SDK/component versions are retained. Dependency solving still checks
# their original manifests, versions and target constraints; no registry fetch.
overrides=ROOT/'projects/mosaico_shell/.offline-deps'
overrides.mkdir(exist_ok=True)
lines=['dependencies:']
for directory in sorted(managed.iterdir()):
    if (directory/'idf_component.yml').is_file():
        lines.extend(['  '+directory.name.replace('__','/')+':',
                      '    override_path: '+json.dumps(str(directory),ensure_ascii=False)])
(overrides/'idf_component.yml').write_text('\n'.join(lines)+'\n')
(overrides/'CMakeLists.txt').write_text('idf_component_register()\n')
print(f'Verified {len(records)} official archives; generated local dependency overrides.')
