"""Exercise real desktop catalog and tile routing helpers with bounded fakes."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[3]
desktop=(ROOT/'projects/mosaico_shell/components/app_desktop/app_desktop.c').read_text()
shell=(ROOT/'projects/mosaico_shell/components/app_shell/app_shell.c').read_text()
reload=desktop[desktop.index('static void reload_catalog('):desktop.index('static esp_gsp_err_t prepare_hub(')]
slots=shell[shell.index('static const char *slot_id('):shell.index('static bool connection_request(')]
start=desktop.index('enum { WORKER_STACK_BYTES')
wait_constants=desktop[start:desktop.index(';',start)+1]
wait_policy=desktop[desktop.index('static unsigned command_wait_ms('):desktop.index('static void worker(')]
harness=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "app_store.h"
enum {SHELL_APPS_PER_PAGE=6,SHELL_ERROR_NONE=0,SHELL_ERROR_START=1,SHELL_EDIT_APPS=1};
typedef enum {SHELL_HOME,SHELL_OPENING,SHELL_WAITING} shell_page_t;
#define APP_STORAGE_ROOT "fake-store"
#define portENTER_CRITICAL(...) ((void)0)
#define portEXIT_CRITICAL(...) ((void)0)
typedef struct {unsigned app_count,app_offset,revision;int error;bool mirror_installed;char app_name[49],apps[6][49];} snapshot_t;
typedef struct {int lock;char app_id[49],executable[192],catalog_ids[6][49];unsigned catalog_offset,version,reported_version;app_store_record_t catalog_record;snapshot_t snapshot;} desktop_t;
static unsigned installed=8;
int app_store_catalog(const char *root,const char *current,bool advance,app_store_record_t *out,unsigned *count){
    assert(!strcmp(root,APP_STORAGE_ROOT));assert(current!=out->app_id);
    unsigned index=0;*count=installed;memset(out,0,sizeof(*out));
    if(!installed)return APP_STORE_NOT_FOUND;
    if(current[0]){index=(unsigned)(current[3]-'0');if(advance)++index;if(index>=installed)index=0;}
    snprintf(out->app_id,sizeof(out->app_id),"app%u",index);strcpy(out->executable,"verified.elf");out->version=1;
    return APP_STORE_OK;
}
struct app_shell {snapshot_t snapshot;struct {void *context;bool (*select_app)(void *,const char *,bool);bool (*manage)(void *,int);bool (*open_mirror)(void *);} platform;};
static char selected[49];static bool managing;
static bool select_app(void *context,const char *id,bool edit){(void)context;strcpy(selected,id);managing=edit;return true;}
'''
tests=r'''
int main(void){
    assert(command_wait_ms("light_camera",SHELL_WAITING)==5);
    assert(command_wait_ms("light_camera",SHELL_HOME)==20);
    assert(command_wait_ms("mirror",SHELL_WAITING)==20);
    desktop_t d={0};strcpy(d.app_id,"app7");
    reload_catalog(&d,false);assert(d.snapshot.app_count==8 && d.snapshot.app_offset==0);
    assert(!strcmp(d.snapshot.apps[0],"app0") && !strcmp(d.snapshot.apps[5],"app5"));
    assert(!strcmp(d.app_id,"app7") && !strcmp(d.executable,"verified.elf"));
    reload_catalog(&d,true);assert(d.snapshot.app_offset==6);
    assert(!strcmp(d.snapshot.apps[0],"app6") && !strcmp(d.snapshot.apps[1],"app7") && !d.snapshot.apps[2][0]);
    reload_catalog(&d,true);assert(d.snapshot.app_offset==0 && !strcmp(d.snapshot.apps[0],"app0"));
    reload_catalog(&d,true);installed=2;reload_catalog(&d,false);
    assert(d.snapshot.app_offset==0 && !strcmp(d.snapshot.apps[1],"app1") && !d.snapshot.apps[2][0]);
    installed=0;reload_catalog(&d,false);assert(!d.snapshot.mirror_installed && !d.version && !d.snapshot.apps[0][0]);
    struct app_shell s={.platform={.select_app=select_app}};
    for(unsigned i=0;i<6;++i)snprintf(s.snapshot.apps[i],49,"app%u",i);
    for(unsigned i=0;i<6;++i){
        int x=80+(int)(i%3)*160,y=178+(int)(i/3)*150;
        assert(slot_at(x,y)==(int)i);assert(select_slot(&s,i,false));
        assert(!strcmp(selected,s.snapshot.apps[i]) && !managing);
        assert(select_slot(&s,i,true) && managing && !strcmp(selected,s.snapshot.apps[i]));
    }
    assert(slot_at(170,184)==-1 && slot_at(80,430)==-1 && !select_slot(&s,6,false));
    s.snapshot.apps[2][0]=0;assert(!select_slot(&s,2,false));
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='desktop-grid-') as directory:
    source=Path(directory)/'test.c';binary=Path(directory)/'test'
    source.write_text(harness+wait_constants+wait_policy+reload+slots+tests)
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-I'+str(ROOT/'projects/mosaico_shell/components/app_store/include'),str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
print('Real desktop helpers: six IDs, page wrap/shrink, empty slots, tap/hold routing passed')
