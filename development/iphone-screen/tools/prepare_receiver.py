#!/usr/bin/env python3
"""Initialize through the official template, then install the receiver overlay.
Never flashes a device. Refuses existing destinations; no partial project re-use.
"""
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
FEATURE = pathlib.Path(__file__).resolve().parents[1]

def main():
    if sys.version_info < (3, 10):
        raise SystemExit('BLOCKED: Python 3.10+ is required. No project was generated.')
    destination = ROOT / 'projects' / 'iphone_screen'
    if destination.exists():
        raise SystemExit('Refusing to overwrite existing projects/iphone_screen')
    template = ROOT / 'submodule/esp-mosaico-utils/mosaico-tools/templates/hello_world'
    fonts = template / 'components/app_hello/ui/fonts'
    required = [fonts / 'DejaVuSans.ttf', fonts / 'DejaVuSans-Bold.ttf',
                ROOT / 'submodule/esp-mosaico-utils/mosaico-tools/tools/mosaico_cli/cli.py']
    for path in required:
        if not path.is_file():
            raise SystemExit('BLOCKED: incomplete pinned utils checkout: ' + str(path))
    subprocess.run([sys.executable, str(ROOT / 'mosaico.py'), 'project', 'init',
                    'iphone_screen', '--dry-run'], cwd=ROOT, check=True)
    subprocess.run([sys.executable, str(ROOT / 'mosaico.py'), 'project', 'init',
                    'iphone_screen'], cwd=ROOT, check=True)
    for source in (FEATURE / 'receiver-overlay').rglob('*'):
        if source.is_file():
            target = destination / source.relative_to(FEATURE / 'receiver-overlay')
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
    # Keep template-owned partition CSV and Recovery configuration intact.
    # Template GSP components remain on disk but are excluded from this build.
    subprocess.run(['git', '-C', str(destination), 'switch', '-c', 'feat/iphone-screen'], check=True)
    print('Receiver source prepared at ' + str(destination))
    print('No firmware has been built or flashed. Run the pinned build doctor next.')

if __name__ == '__main__':
    main()
