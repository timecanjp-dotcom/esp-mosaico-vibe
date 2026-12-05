#!/usr/bin/env python3
"""Build actual RISC-V ELF probes separately from the resident firmware."""
from pathlib import Path
import hashlib, json, shlex, subprocess
ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parents[1]
# Prefer the resident container's configured toolchain. The old standalone
# iphone_screen build is optional and may be absent after workspace migration.
probe_build = next((ROOT/name/'build' for name in ('projects/mosaico_shell', 'projects/iphone_screen')
    if (ROOT/name/'build/compile_commands.json').is_file()
    and (ROOT/name/'build/toolchain/cflags').is_file()), None)
if probe_build is None:
    raise SystemExit('No configured esp32s31 build/toolchain; configure mosaico_shell first')
commands = json.loads((probe_build/'compile_commands.json').read_text())
compiler = next((shlex.split(e['command'])[0] for e in commands
    if Path(shlex.split(e['command'])[0]).name == 'riscv32-esp-elf-gcc'), None)
if compiler is None or not Path(compiler).is_file():
    raise SystemExit('Configured RISC-V compiler is missing; restore the pinned SDK environment')
flags = shlex.split((probe_build/'toolchain/cflags').read_text())
if '-mtune=esp32s31' not in flags:
    raise SystemExit('Probe toolchain is not configured for esp32s31')
print('Probe toolchain:', probe_build)
# Standalone relocatable apps must not inherit picolibc's bare-metal memory map.
flags = [flag for flag in flags if not flag.startswith('-specs=')]
for app, version in [('probe_a',1), ('probe_a',2), ('probe_b',1), ('lifecycle_probe',1), ('mirror',1)]:
    out = HERE/'out'/app/str(version)
    out.mkdir(parents=True, exist_ok=True)
    elf = out/'app.elf'
    subprocess.run([compiler, *flags, '-Os','-fPIC','-shared','-nostdlib','-nostartfiles',
        '-Wl,-e,app_main','-Wl,--hash-style=sysv','-Wl,--no-undefined',
        '-fno-builtin','-I',str(HERE/'sdk'),
        f'-DAPP_VERSION={version}',str(HERE/'apps'/app/'main.c'),'-o',str(elf)], check=True)
    layout = subprocess.run([compiler.replace('-gcc','-readelf'),'-l',str(elf)],
                            capture_output=True,text=True,check=True).stdout
    loads = [line.split() for line in layout.splitlines() if line.strip().startswith('LOAD ')]
    starts = [int(row[2],16) for row in loads]
    ends = [int(row[2],16)+int(row[5],16) for row in loads]
    assert starts and max(ends)-min(starts) < 65536, 'Probe has sparse address layout'
    content = elf.read_bytes()
    assert content[:6] == b'\x7fELF\x01\x01', 'Expected 32-bit little endian ELF'
    assert int.from_bytes(content[18:20],'little') == 243, 'Expected RISC-V'
    manifest = dict(schema=1, app_id=app, version=version,
                    abi=2 if app in ('lifecycle_probe','mirror') else 1, target='esp32s31',
                    executable='app.elf', size=len(content), sha256=hashlib.sha256(content).hexdigest())
    (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
    print(app, version, len(content), manifest['sha256'][:12])
