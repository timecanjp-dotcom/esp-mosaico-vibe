"""Compile the App-owned GSP bundle and portable numeric bind/action IDs."""
from pathlib import Path
import argparse
import json
import os
import re
import subprocess

APP=Path(__file__).resolve().parents[1]
ROOT=APP.parents[1]

def identifiers(api, output):
    scene=json.loads(api.read_text())['scenes']
    if len(scene)!=1:raise ValueError('Radio UI must have one scene')
    lines=['#pragma once']
    for kind,prefix,field in (('binds','UI_BIND_','bind_id'),('callbacks','UI_ACTION_','action_id')):
        for entry in scene[0][kind]:
            if not re.fullmatch('[a-z][a-z0-9_]*',entry['name']):raise ValueError('Invalid generated identifier')
            lines.append(f"#define {prefix}{entry['name'].upper()} {entry[field]}u")
    names=(APP/'components/app_radio/ui/station-characters.txt').read_text().rstrip('\n')
    lines.append('#define RADIO_STATION_CHARSET '+json.dumps(names,ensure_ascii=False))
    output.mkdir(parents=True,exist_ok=True)
    (output/'radio_ui_ids.h').write_text('\n'.join(lines)+'\n')

def compile_scene(output):
    output.mkdir(parents=True,exist_ok=True)
    compiler=Path(os.environ.get('GSPC_EXECUTABLE',ROOT/'.tools/gsp/gspc-0.6.1/gspc'))
    subprocess.run([str(compiler),'pack',str(APP/'components/app_radio/ui/main.json'),
        '--pixel-format','rgb565','--platform-soc','esp32s31','--psram','--ppa','--disable-jpeg',
        '--deployable','--gen-dir',str(output),'--api-header',str(output/'bundle_gsp.h'),
        '--output',str(output/'app.gspb')],check=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    identifiers(output/'bundle_gsp.api.json',output)
    data=(output/'app.gspb').read_bytes()
    if not data or len(data)>2*1024*1024:raise ValueError('UI bundle exceeds service limit')
    chunks=[','.join(f'0x{x:02x}' for x in data[i:i+24]) for i in range(0,len(data),24)]
    (output/'radio_ui_bundle.c').write_text('#include <stddef.h>\n'
        'const unsigned char radio_ui_bundle[] __attribute__((aligned(64)))={\n'+
        ',\n'.join(chunks)+'\n};\nconst size_t radio_ui_bundle_size=sizeof(radio_ui_bundle);\n')
    return output

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--api',type=Path)
    args=parser.parse_args()
    if args.api:identifiers(args.api,args.output)
    else:compile_scene(args.output)
