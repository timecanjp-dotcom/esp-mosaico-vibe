#!/usr/bin/env python3
"""Select the supported GSP JPEG Kconfig flag without resetting SDK settings.
Current camera/mirror use the platform's hardware JPEG API and raw GSP canvas.
No firmware/partition/device changes; the IDF build regenerates configuration.
"""
import os
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[3]
compact=os.environ.get('MOSAICO_SIZE_PROFILE','compact')!='baseline'
setting='# CONFIG_ESP_GSP_ENABLE_JPEG is not set' if compact else 'CONFIG_ESP_GSP_ENABLE_JPEG=y'
# Defaults handle fresh builds. ESP-IDF intentionally gives an existing
# sdkconfig precedence, so update only this single selected profile setting.
path=ROOT/'projects/mosaico_shell/build/sdkconfig'
if path.exists():
    before=path.read_text()
    pattern=r'(?m)^(?:CONFIG_ESP_GSP_ENABLE_JPEG=.*|# CONFIG_ESP_GSP_ENABLE_JPEG is not set)$'
    after=re.sub(pattern,setting,before)
    if not re.search(pattern,before):after=before.rstrip()+'\n'+setting+'\n'
    if after!=before:path.write_text(after)
print('Container profile: '+('compact; platform hardware JPEG retained, unused GSP JPEG decoder disabled' if compact else 'baseline'))
