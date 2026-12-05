#!/usr/bin/env python3
"""Select supported camera/display Kconfig flags without resetting SDK settings.
Current camera/mirror use the platform's hardware JPEG API and raw GSP canvas.
No firmware/partition/device changes; the IDF build regenerates configuration.
"""
import os
from pathlib import Path
import re

ROOT=Path(__file__).resolve().parents[3]
def configure(path,compact):
    if not path.exists():return
    before=path.read_text()
    after=before
    settings={'CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC':'n','CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC':'y',
        'CONFIG_MBEDTLS_HARDWARE_AES':'n',
        'CONFIG_MBEDTLS_HARDWARE_SHA':'n','CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS':'y',
        'CONFIG_ESP_AUDIO_SIMPLE_PLAYER_CH_CVT_EN':'y',
        'CONFIG_AUDIO_SIMPLE_PLAYER_CH_CVT_DEST':'2',
        'CONFIG_AUDIO_DECODER_AAC_SUPPORT':'y','CONFIG_AUDIO_SIMPLE_DEC_TS_SUPPORT':'y',
        'CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP':'y','CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL':'1024',
        'CONFIG_LWIP_TCP_WND_DEFAULT':'14400','CONFIG_LWIP_TCP_RECVMBOX_SIZE':'12',
        'CONFIG_ESP_GSP_ENABLE_JPEG':'n' if compact else 'y',
        'CONFIG_CAMERA_SC101IOT_DVP_YUV422_1280X720_25FPS':'y',
        'CONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_1280X720_15FPS':'n',
        'CONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_1280X720_25FPS':'n',
        'CONFIG_CAMERA_SC101IOT_DVP_YUV422_640X480_15FPS':'y',
        'CONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_640X480_15FPS':'y'}
    for key,value in settings.items():
        setting='# '+key+' is not set' if value=='n' else key+'='+value
        pattern=r'(?m)^(?:'+re.escape(key)+r'=.*|# '+re.escape(key)+r' is not set)$'
        if re.search(pattern,after):after=re.sub(pattern,setting,after)
        else:after=after.rstrip()+'\n'+setting+'\n'
    if after!=before:path.write_text(after)
if __name__=='__main__':
    compact=os.environ.get('MOSAICO_SIZE_PROFILE','compact')!='baseline'
    configure(ROOT/'projects/mosaico_shell/build/sdkconfig',compact)
    print('Container profile: SC101IOT VGA15; '+('compact, platform hardware JPEG retained' if compact else 'baseline'))
