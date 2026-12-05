"""Exercise production brightness policy with explicit panel/NVS failures."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
with tempfile.TemporaryDirectory(prefix='brightness-test-') as directory:
    out = Path(directory)
    header = '''#ifndef BRIGHTNESS_TEST_TYPES
#define BRIGHTNESS_TEST_TYPES
#include <stdbool.h>
#include <stdint.h>
typedef int esp_err_t;
typedef unsigned nvs_handle_t;
enum {ESP_OK=0,ESP_ERR_INVALID_ARG=1,ESP_ERR_NVS_NOT_FOUND=2,NVS_READONLY=0,NVS_READWRITE=1};
int bsp_display_brightness_set(int);
int nvs_open(const char *,int,nvs_handle_t *);
int nvs_get_u8(nvs_handle_t,const char *,uint8_t *);
int nvs_set_u8(nvs_handle_t,const char *,uint8_t);
int nvs_commit(nvs_handle_t);
void nvs_close(nvs_handle_t);
unsigned app_display_brightness_get(void);
int app_display_brightness_restore(void);
int app_display_brightness_set(unsigned);
typedef enum {APP_DISPLAY_BLANK_BUTTON=1,APP_DISPLAY_BLANK_MOTION_CAMERA=2} app_display_blank_reason_t;
int app_display_blank_set(app_display_blank_reason_t,bool);
bool app_display_blank_get(app_display_blank_reason_t);
#endif
'''
    for name in ['app_display.h', 'nvs.h', 'bsp/display.h']:
        p = out / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(header)
    test = out / 'test.c'
    test.write_text('''#include "app_display.h"
#include <assert.h>
#include <string.h>
static int stored=-1,pending,panel=100,open_error,panel_error,commit_error,closes;
int bsp_display_brightness_set(int value){if(panel_error)return panel_error;panel=value;return 0;}
int nvs_open(const char *name,int mode,nvs_handle_t *out){assert(!strcmp(name,"mosaico_ui"));if(open_error)return open_error;if(mode==NVS_READONLY && stored<0)return ESP_ERR_NVS_NOT_FOUND;*out=1;return 0;}
int nvs_get_u8(nvs_handle_t n,const char *key,uint8_t *value){assert(n==1 && !strcmp(key,"screen_pct"));*value=(uint8_t)stored;return 0;}
int nvs_set_u8(nvs_handle_t n,const char *key,uint8_t value){assert(n==1 && !strcmp(key,"screen_pct"));pending=value;return 0;}
int nvs_commit(nvs_handle_t n){assert(n==1);if(commit_error)return commit_error;stored=pending;return 0;}
void nvs_close(nvs_handle_t n){assert(n==1);++closes;}
int main(void){
 assert(app_display_brightness_restore()==0 && panel==100 && stored==-1);
 stored=50;assert(app_display_brightness_restore()==0 && panel==50 && app_display_brightness_get()==50);
 stored=0;assert(app_display_brightness_restore()==0 && panel==100);
 assert(app_display_brightness_set(70)==0 && stored==70 && panel==70);
 panel_error=9;assert(app_display_brightness_set(60)==9 && stored==70 && app_display_brightness_get()==70);panel_error=0;
 open_error=8;assert(app_display_brightness_set(80)==8 && stored==70 && panel==80 && app_display_brightness_get()==80);open_error=0;
 commit_error=7;assert(app_display_brightness_set(90)==7 && stored==70 && panel==90);commit_error=0;
 assert(app_display_brightness_restore()==0 && panel==70 && app_display_brightness_get()==70);
 assert(app_display_brightness_set(0)==ESP_ERR_INVALID_ARG && app_display_brightness_set(101)==ESP_ERR_INVALID_ARG && panel==70);
 assert(closes==5);
 assert(app_display_blank_set(APP_DISPLAY_BLANK_BUTTON,true)==0 && panel==0 && stored==70);
 assert(app_display_blank_get(APP_DISPLAY_BLANK_BUTTON));
 assert(app_display_blank_set(APP_DISPLAY_BLANK_MOTION_CAMERA,true)==0 && panel==0);
 assert(app_display_brightness_set(45)==0 && panel==0 && stored==45);
 assert(app_display_blank_set(APP_DISPLAY_BLANK_BUTTON,false)==0 && panel==0);
 panel_error=9;
 assert(app_display_blank_set(APP_DISPLAY_BLANK_MOTION_CAMERA,false)==9 && app_display_blank_get(APP_DISPLAY_BLANK_MOTION_CAMERA));
 panel_error=0;
 assert(app_display_blank_set(APP_DISPLAY_BLANK_MOTION_CAMERA,false)==0 && panel==45);
 return 0;
}
''')
    binary = out / 'test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-I'+str(out), str(test),
                    str(ROOT/'projects/mosaico_shell/components/app_display/display_brightness.c'),
                    '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('Brightness: defaults, persistence, bounds, panel/storage failures and restore passed')
