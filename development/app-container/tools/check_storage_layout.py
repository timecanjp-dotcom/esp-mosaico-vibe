"""Validate intended source partition changes without writing a device."""
from pathlib import Path
import csv,json,subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[3]
def rows(path):
    result={}
    for line in path.read_text().splitlines():
        if not line.strip() or line.lstrip().startswith('#'):continue
        row=[v.strip() for v in next(csv.reader([line]))]
        result[row[0]]=(row[1],row[2],int(row[3],0),int(row[4],0),row[5] if len(row)>5 else '')
    return result
old=rows(ROOT/'projects/iphone_screen/partitions.csv');new=rows(ROOT/'projects/mosaico_shell/partitions.csv')
for name in ['otadata','phy_init','sysmeta','vibe_mode','coredump','nvs','ui_apps']:
    assert old[name]==new[name],f'Protected partition changed: {name}'
assert new['main_app']==('app','ota_0',0x210000,0x400000,'')
assert new['app_store']==('data','littlefs',0x610000,0x8f0000,'')
assert new['app_store'][2]+new['app_store'][3]==new['ui_apps'][2]
assert new['main_app'][2]+new['main_app'][3]==new['app_store'][2]
firmware=ROOT/'projects/mosaico_shell/build/mosaico_shell.bin'
if firmware.exists():assert firmware.stat().st_size<=new['main_app'][3]
with tempfile.TemporaryDirectory() as directory:
    sdk_python=ROOT/'.tools/espressif/python_env/idf6.2_py3.12_env/bin/python'
    result=subprocess.run([str(sdk_python),str(ROOT/'.tools/esp-idf-7b9cc1ac/components/partition_table/gen_esp32part.py'),
        str(ROOT/'projects/mosaico_shell/partitions.csv'),str(Path(directory)/'partitions.bin')],capture_output=True,text=True)
    if result.returncode:raise SystemExit(result.stderr[-2000:])
print('Layout: immutable prefix/NVS/ui_apps preserved; 4 MiB host and 8.94 MiB app store validated')
