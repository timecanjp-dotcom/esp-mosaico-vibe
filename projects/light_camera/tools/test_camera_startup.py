"""Run the real BSP stream-start function with explicit ioctl/sensor fakes.

This tests startup time-budget selection, restoration and rollback, rather than
pretending the host has a physical SC101IOT sensor.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[3]
source=(ROOT/'submodule/esp-mosaico-bsp/components/mosaico_module_camera/mosaico_camera.c').read_text()
start=source.index('esp_err_t mosaico_camera_start_stream(')
end=source.index('\nesp_err_t mosaico_camera_stop_stream(',start)
function=source[start:end]
harness=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/time.h>
typedef int esp_err_t;
enum { ESP_OK=0,ESP_ERR_INVALID_ARG=-1,ESP_ERR_INVALID_STATE=-2,ESP_ERR_TIMEOUT=-3,VIDIOC_S_DQBUF_TIMEOUT=1,portMAX_DELAY=0 };
typedef struct {bool streaming,power_down,tuning_applied;int lock,fd;struct {unsigned frame_timeout_ms;bool apply_module_tuning;} config;struct {unsigned buffer_count;} info;} camera_t;
typedef camera_t *mosaico_camera_handle_t;
static unsigned active_timeout,calls,drained,stops;
static bool fail_discard,fail_restore;
#define ESP_RETURN_ON_FALSE(condition,code,tag,message) do {if(!(condition))return code;}while(0)
#define ESP_LOGE(...) ((void)0)
#define xSemaphoreTake(...) ((void)0)
#define xSemaphoreGive(...) ((void)0)
static int queue_all_buffers(camera_t *c){(void)c;return 0;}
static int start_stream(camera_t *c){c->streaming=true;return 0;}
static int stop_stream(camera_t *c){++stops;c->streaming=false;return 0;}
static bool camera_is_ov3640(camera_t *c){(void)c;return false;}
static int apply_module_tuning(int fd){(void)fd;return 0;}
static int configure_flash_idle(camera_t *c){(void)c;return 0;}
static int camera_ioctl(int fd,int op,void *value,const char *name){
    (void)fd;(void)name;assert(op==VIDIOC_S_DQBUF_TIMEOUT);++calls;
    struct timeval *t=value;active_timeout=(unsigned)(t->tv_sec*1000+t->tv_usec/1000);
    if(fail_restore && calls==2)return ESP_ERR_INVALID_STATE;
    return 0;
}
static int discard_stream_frames(camera_t *c,unsigned count){
    (void)c;assert(count==2);assert(active_timeout>=1000);++drained;
    return fail_discard ? ESP_ERR_TIMEOUT : 0;
}
'''
tests=r'''
int main(void){
    assert(mosaico_camera_start_stream(0)==ESP_ERR_INVALID_ARG);
    for(unsigned budget=30;budget<=1500;budget+=1470){
        camera_t c={.config={.frame_timeout_ms=budget},.info={.buffer_count=2}};
        calls=drained=stops=0;
        assert(mosaico_camera_start_stream(&c)==0 && c.streaming);
        assert(calls==2 && drained==1 && active_timeout==budget && stops==0);
        assert(mosaico_camera_start_stream(&c)==0 && calls==2);
    }
    for(unsigned fault=0;fault<2;++fault){
        camera_t c={.config={.frame_timeout_ms=30},.info={.buffer_count=2}};
        calls=drained=stops=0;fail_discard=fault==0;fail_restore=fault==1;
        assert(mosaico_camera_start_stream(&c)!=0 && !c.streaming);
        assert(calls==2 && active_timeout==30 && stops==1);
    }
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='camera-startup-') as directory:
    c=Path(directory)/'test.c';binary=Path(directory)/'test'
    c.write_text(harness+function+tests)
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(c),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
print('Real BSP startup: warmup, short poll restoration, repeated start and failure rollback passed')
