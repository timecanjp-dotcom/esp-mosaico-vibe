from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[3];s=(root/'projects/mosaico_shell/components/app_desktop/app_desktop.c').read_text();code=s[s.index('static esp_err_t control_rpc('):s.index('static esp_err_t status_rpc(')]
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)/'test.c';p.write_text('''#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef int esp_err_t;typedef int desktop_t;
typedef struct {const uint8_t *payload;size_t payload_size;} esp_iris_rpc_request_t;
enum {ESP_OK=0,ESP_ERR_INVALID_ARG=1,ESP_ERR_INVALID_STATE=2,COMMAND_OPEN=3,COMMAND_HOME=4};
static char selected[49];static int submitted;static bool busy;
static bool select_app(desktop_t *d,const char *id,bool edit){(void)d;assert(!edit);strcpy(selected,id);return !busy;}
static bool submit(desktop_t *d,int c){(void)d;submitted=c;return !busy;}
'''+code+'''
int main(void){
 uint8_t out[4];size_t n=0;esp_iris_rpc_request_t r={(void *)"\\1light_camera",13};
 assert(control_rpc(&r,out,4,&n,0)==0 && !strcmp(selected,"light_camera") && n==4);
 r.payload=(void *)"\\1bad/name";r.payload_size=9;assert(control_rpc(&r,out,4,&n,0)==1);
 r.payload=(void *)"\\1A";r.payload_size=2;assert(control_rpc(&r,out,4,&n,0)==1);
 r.payload=(void *)"\\1";r.payload_size=1;assert(control_rpc(&r,out,4,&n,0)==0 && submitted==3);
 r.payload=(void *)"\\2";assert(control_rpc(&r,out,4,&n,0)==0 && submitted==4);
 busy=true;assert(control_rpc(&r,out,4,&n,0)==2);
 r.payload=0;assert(control_rpc(&r,out,4,&n,0)==1);
}
''');subprocess.run(['cc','-Wall','-Wextra','-Werror',str(p),'-o',tmp+'/test'],check=True);subprocess.run([tmp+'/test'],check=True)
print('Desktop target RPC: valid IDs, rejected paths/case/null, busy and legacy open/home passed')
