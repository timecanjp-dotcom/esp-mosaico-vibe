"""Exercise the real resident BSP key service with explicit GPIO/timer fakes."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[3]
COMPONENT=ROOT/'submodule/esp-mosaico-bsp/components/mosaico_module_interact_keys'
TYPES=r'''#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef int esp_err_t;
enum {ESP_OK=0,ESP_FAIL=-1,ESP_ERR_INVALID_ARG=-2,ESP_ERR_INVALID_STATE=-3,
 ESP_ERR_NOT_FOUND=-4,ESP_ERR_TIMEOUT=-5,GPIO_NUM_13=13,GPIO_NUM_12=12,
 MOSAICO_BOARD_TYPE_INTERACT=0x16,MOSAICO_MODULE_MGR_SLOT_AUTO=2,
 MOSAICO_MODULE_PRESENCE_PRESENT=1,MOSAICO_MODULE_DESCRIPTOR_VALID=1,
 BUTTON_PRESS_DOWN=0,BUTTON_PRESS_UP=1};
typedef int gpio_num_t;
typedef int bsp_subboard_slot_t;
typedef struct {int slot;unsigned id;} mosaico_module_lease_t;
typedef struct {int presence,descriptor_state;struct {int board_type;} eeprom;} mosaico_module_mgr_info_t;
typedef struct {int expected_type,slot;unsigned timeout_ms;} mosaico_module_mgr_claim_config_t;
typedef void *button_handle_t;
typedef void (*button_cb_t)(void *,void *);
typedef struct {unsigned unused;} button_config_t;
typedef struct {int gpio_num,active_level;} button_gpio_config_t;
int mosaico_module_mgr_init(const void *);
int mosaico_module_mgr_claim(const mosaico_module_mgr_claim_config_t *,mosaico_module_lease_t *);
int mosaico_module_mgr_release(const mosaico_module_lease_t *);
int mosaico_module_mgr_get_info(int,mosaico_module_mgr_info_t *);
int bsp_subboard_map_gpio(int,int);
int gpio_get_level(int);
int iot_button_new_gpio_device(const button_config_t *,const button_gpio_config_t *,button_handle_t *);
int iot_button_register_cb(button_handle_t,int,const void *,button_cb_t,void *);
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
'''
TEST=r'''
#include "mosaico_interact_keys.h"
#include "types.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static bool present,claimed;static int board_type=0x16,info_error,init_error;
static int fail_create=-1,fail_register=-1,release_error;
static unsigned creations,registrations,releases;
static int levels[64];
typedef struct {int gpio;button_cb_t cb[2];void *context[2];} button_t;
static button_t buttons[2];
int mosaico_module_mgr_init(const void *p){assert(!p);return init_error;}
int mosaico_module_mgr_claim(const mosaico_module_mgr_claim_config_t *c,mosaico_module_lease_t *out){
 assert(c->expected_type==0x16 && c->slot==2 && c->timeout_ms==1);
 if(!present || board_type!=0x16)return ESP_ERR_TIMEOUT;
 assert(!claimed);claimed=true;*out=(mosaico_module_lease_t){.slot=1,.id=1};return 0;
}
int mosaico_module_mgr_release(const mosaico_module_lease_t *p){assert(claimed && p->slot==1);++releases;if(release_error)return release_error;claimed=false;return 0;}
int mosaico_module_mgr_get_info(int slot,mosaico_module_mgr_info_t *out){
 assert(claimed && slot==1);if(info_error)return info_error;
 *out=(mosaico_module_mgr_info_t){.presence=present,.descriptor_state=1,.eeprom={.board_type=board_type}};return 0;
}
int bsp_subboard_map_gpio(int slot,int gpio){assert(slot==1);assert(gpio==13 || gpio==12);return gpio==13 ? 11 : 10;}
int gpio_get_level(int gpio){assert(gpio==11 || gpio==10);return levels[gpio];}
int iot_button_new_gpio_device(const button_config_t *c,const button_gpio_config_t *g,button_handle_t *out){
 assert(!c->unused && g->active_level==0 && creations<2);
 if((int)creations==fail_create)return ESP_FAIL;
 buttons[creations].gpio=g->gpio_num;*out=&buttons[creations++];return 0;
}
int iot_button_register_cb(button_handle_t h,int event,const void *args,button_cb_t cb,void *context){
 assert(!args && event>=0 && event<2);
 if((int)registrations==fail_register)return ESP_FAIL;
 button_t *b=h;b->cb[event]=cb;b->context[event]=context;++registrations;return 0;
}
static void emit(unsigned i,bool down){button_t *b=&buttons[i];int event=down ? BUTTON_PRESS_DOWN : BUTTON_PRESS_UP;levels[b->gpio]=!down;assert(b->cb[event]);b->cb[event](b,b->context[event]);}
static uint32_t take(void){uint32_t events=99;assert(mosaico_interact_keys_take(&events)==0);return events;}
int main(int argc,char **argv){
 assert(argc==2);int fault=atoi(argv[1]);levels[11]=levels[10]=1;
 assert(mosaico_interact_keys_take(NULL)==ESP_ERR_INVALID_ARG);
 mosaico_interact_keys_set_active(true);
 if(fault){
  present=true;
  if(fault==1)fail_create=0;
  if(fault==2)fail_create=1;
  if(fault==3)fail_register=1;
  if(fault==4){fail_create=0;release_error=ESP_FAIL;}
  if(fault==5)init_error=ESP_FAIL;
  assert(mosaico_interact_keys_start()==ESP_FAIL);
  if(fault==1 || fault==5){
   assert(!claimed && !creations);fail_create=-1;init_error=0;
   assert(mosaico_interact_keys_start()==0 && creations==2);return 0;
  }
  unsigned count=creations;assert(mosaico_interact_keys_start()==ESP_FAIL && creations==count && claimed);
  uint32_t events=99;assert(mosaico_interact_keys_take(&events)==ESP_FAIL && !events);return 0;
 }
 assert(mosaico_interact_keys_start()==ESP_ERR_TIMEOUT && !creations);
 present=true;board_type=3;assert(mosaico_interact_keys_start()==ESP_ERR_TIMEOUT && !creations);
 board_type=0x16;levels[11]=0;
 assert(mosaico_interact_keys_start()==0 && creations==2 && registrations==4);
 assert(mosaico_interact_keys_start()==0 && creations==2);
 emit(0,true);assert(take()==0);emit(0,false);emit(0,true);assert(take()==MOSAICO_INTERACT_KEY_L);
 emit(0,true);assert(take()==0);emit(1,true);assert(take()==MOSAICO_INTERACT_KEY_R);
 emit(0,false);emit(1,false);emit(0,true);emit(1,true);assert(take()==3 && take()==0);
 mosaico_interact_keys_set_active(false);emit(1,false);emit(1,true);assert(take()==0);
 mosaico_interact_keys_set_active(true);assert(take()==0);emit(1,false);emit(1,true);assert(take()==2);
 emit(0,false);emit(0,true);present=false;uint32_t events=99;
 assert(mosaico_interact_keys_take(&events)==ESP_ERR_NOT_FOUND && events==0);
 present=true;assert(take()==0);emit(0,false);emit(0,true);assert(take()==1);
 info_error=ESP_FAIL;assert(mosaico_interact_keys_take(&events)==ESP_FAIL && !events);
 info_error=0;assert(take()==0);board_type=3;assert(mosaico_interact_keys_take(&events)==ESP_ERR_NOT_FOUND && !events);
 assert(claimed && !releases);puts("BSP keys: validated slot, press/hold, foreground, removal and ownership passed");return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='mosaico-keys-test-') as directory:
    folder=Path(directory);(folder/'types.h').write_text(TYPES)
    for name in ['esp_err.h','bsp/subboard.h','mosaico_module_mgr.h','button_gpio.h','iot_button.h','esp_log.h']:
        path=folder/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text('#include "types.h"\n')
    test=folder/'test.c';test.write_text(TEST);binary=folder/'test'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I'+str(folder),'-I'+str(COMPONENT/'include'),str(COMPONENT/'mosaico_interact_keys.c'),
        str(test),'-o',str(binary)],check=True)
    for fault in range(6):subprocess.run([str(binary),str(fault)],check=True)
print('Resident key initialization failures and bounded ownership passed')
