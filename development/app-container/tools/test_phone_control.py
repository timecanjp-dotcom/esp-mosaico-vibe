"""Verify the desktop's phone dispatcher and settings command queue."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
components = root / "projects/mosaico_shell/components"
source = (components / "app_desktop/app_desktop.c").read_text()
api = (components / "app_platform/include/app_platform.h").read_text()
dispatcher = source[source.index("static app_phone_result_t perform_phone("):
                    source.index("static void poll_phone(")]
queue_types = source[source.index("enum { COMMAND_OPEN"):source.index("enum { WORKER_STACK_BYTES")]
queue_submit = source[source.index("static bool connection_action("):source.index("static bool open_mirror(")]
hotspot = source[source.index("static void close_home_hotspot("):source.index("static bool select_current(")]
shell = (components / "app_shell/include/app_shell.h").read_text()
actions = shell[shell.index("typedef enum { CONN_SETTINGS"):shell.index("typedef enum { SHELL_ERROR_NONE")]
enums = api[api.index("typedef enum"):api.index("typedef struct app_platform")]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <string.h>
static desktop_command_t received;
enum { pdTRUE = 1 };
static int xQueueSend(void *queue,const desktop_command_t *request,int timeout) {
    assert(queue==&received && timeout==0);
    received=*request;
    return pdTRUE;
}
typedef enum { APP_RUNTIME_HOME, APP_RUNTIME_ACTIVE, APP_RUNTIME_STOPPING } app_runtime_state_t;
typedef enum { SHELL_HOME,SHELL_HOTSPOT,SHELL_STOPPING } shell_page_t;
typedef enum { SHELL_ERROR_NONE,SHELL_ERROR_STOP,SHELL_ERROR_MANAGE,SHELL_ERROR_HOTSPOT } shell_error_t;
enum { MOSAICO_OK, MOSAICO_BUSY };
enum { ESP_OK };
#define MOSAICO_HOTSPOT_PASSWORD "88888888"
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
typedef struct {
    int *runtime;
    bool capture;
    bool busy;
    bool selected;
    int close_result;
    unsigned closes,actions;
    void *installer,*platform;
    void *commands;
    void *connectivity;
    int lock;
    bool ap,release_fails;
    unsigned hotspot_opens;
    bool hotspot_releasing,hotspot_disabling,hotspot_return_home;
    shell_error_t hotspot_release_error;
    char app_id[49];
    struct {
        shell_page_t page;
        unsigned revision;
        char hotspot_password[13];
        struct { struct { bool ap_active; } wifi; } connections;
    } snapshot;
} desktop_t;
static int state;
static app_runtime_state_t app_runtime_state(int *r) {return *r;}
static bool app_transfer_rpc_busy(void *p) {return ((desktop_t*)p)->busy;}
static bool app_platform_capture_active(void *p) {return ((desktop_t*)p)->capture;}
static bool app_platform_phone_action(void *p,app_phone_action_t a) {
    assert(a==PHONE_RECORD_STOP || a==PHONE_MIRROR || a==PHONE_PHOTO);
    ++((desktop_t*)p)->actions;
    return true;
}
static int app_runtime_close(int *r);
static void publish(desktop_t *d,int page,int error) {(void)error;d->snapshot.page=page;}
static void refresh_connections(desktop_t *d) {d->snapshot.connections.wifi.ap_active=d->ap;}
static int app_platform_home_hotspot_close(void *p) {(void)p;return MOSAICO_OK;}
static int app_platform_home_hotspot_open(void *p,char *password,size_t size)
{
    desktop_t *d=p;
    assert(d->ap && size>=sizeof(MOSAICO_HOTSPOT_PASSWORD));
    strcpy(password,MOSAICO_HOTSPOT_PASSWORD);
    ++d->hotspot_opens;return MOSAICO_OK;
}
static int app_connectivity_ap_acquire(void *p) {((desktop_t*)p)->ap=true;return ESP_OK;}
static bool app_connectivity_ap_active(void *p) {return ((desktop_t*)p)->ap;}
static int app_connectivity_ap_release(void *p)
{
    desktop_t *d=p;
    if(d->release_fails)return MOSAICO_BUSY;
    d->ap=false;return ESP_OK;
}
static bool select_current(desktop_t *d,const char *id) {
    strcpy(d->app_id,id);d->selected=true;return true;
}
static bool open_current(desktop_t *d) {assert(d->selected);*d->runtime=APP_RUNTIME_ACTIVE;return true;}
static desktop_t context;
static int app_runtime_close(int *r) {
    ++context.closes;
    *r=context.close_result==MOSAICO_OK ? APP_RUNTIME_HOME : APP_RUNTIME_STOPPING;
    return context.close_result;
}
'''
checks = r'''
int main(void) {
    desktop_t *d=&context;
    d->runtime=&state;d->platform=d;d->installer=d;
    state=APP_RUNTIME_ACTIVE;strcpy(d->app_id,"voice_recorder");d->capture=true;
    assert(perform_phone(d,PHONE_MIRROR)==PHONE_BUSY && !d->closes);
    assert(perform_phone(d,PHONE_RECORD_STOP)==PHONE_DONE && d->actions==1);
    assert(perform_phone(d,PHONE_MIRROR_STOP)==PHONE_DONE && !d->closes);
    d->capture=false;d->close_result=MOSAICO_BUSY;
    assert(perform_phone(d,PHONE_PHOTO)==PHONE_PENDING && state==APP_RUNTIME_STOPPING && d->closes==1);
    state=APP_RUNTIME_HOME;d->snapshot.page=SHELL_HOME;d->busy=true;
    assert(perform_phone(d,PHONE_PHOTO)==PHONE_BUSY && !d->selected);
    d->busy=false;d->snapshot.page=SHELL_HOTSPOT;
    assert(perform_phone(d,PHONE_PHOTO)==PHONE_DONE && state==APP_RUNTIME_ACTIVE);
    assert(!strcmp(d->app_id,"light_camera") && d->actions==2);
    d->commands=&received;
    assert(connection_action(d,CONN_BT_TOGGLE,""));
    assert(received.command==COMMAND_CONNECTION_BASE+CONN_BT_TOGGLE);
    assert(connection_action(d,CONN_HEADPHONES,""));
    assert(received.command==COMMAND_CONNECTION_BASE+CONN_HEADPHONES);
    assert(connection_action(d,CONN_HEADPHONE_SCAN,""));
    assert(connection_action(d,CONN_HEADPHONE_CONNECT,"000000000001"));
    assert(received.command==COMMAND_CONNECTION_BASE+CONN_HEADPHONE_CONNECT);
    assert(!strcmp(received.argument,"000000000001"));
    assert(connection_action(d,CONN_HEADPHONE_DISCONNECT,""));
    assert(connection_action(d,CONN_HEADPHONE_NEXT,""));
    assert(!connection_action(d,CONN_ACTION_COUNT,""));
    d->snapshot.page=SHELL_HOME;d->connectivity=d;
    toggle_home_hotspot(d);
    assert(!d->ap && d->snapshot.page==SHELL_HOTSPOT && !d->hotspot_opens);
    toggle_home_hotspot(d);
    assert(d->ap && d->snapshot.page==SHELL_HOTSPOT && d->hotspot_opens==1);
    close_home_hotspot(d,SHELL_ERROR_NONE,true);
    assert(d->ap && d->snapshot.page==SHELL_HOME);
    toggle_home_hotspot(d);
    assert(d->ap && d->snapshot.page==SHELL_HOTSPOT && d->hotspot_opens==1);
    d->release_fails=true;toggle_home_hotspot(d);
    assert(d->ap && d->hotspot_releasing && d->snapshot.page==SHELL_HOTSPOT);
    d->release_fails=false;
    close_home_hotspot(d,d->hotspot_release_error,d->hotspot_return_home);
    assert(!d->ap && !d->hotspot_releasing && !d->snapshot.hotspot_password[0]);
    assert(d->snapshot.page==SHELL_HOTSPOT && !d->snapshot.connections.wifi.ap_active);
    close_home_hotspot(d,SHELL_ERROR_NONE,true);
    toggle_home_hotspot(d);
    assert(!d->ap && d->snapshot.page==SHELL_HOTSPOT && d->hotspot_opens==1);
    toggle_home_hotspot(d);
    assert(d->ap && d->snapshot.page==SHELL_HOTSPOT && d->hotspot_opens==2);
    close_home_hotspot(d,SHELL_ERROR_NONE,true);
    strcpy(d->app_id,"mirror");state=APP_RUNTIME_ACTIVE;d->close_result=MOSAICO_OK;
    d->release_fails=true;
    assert(perform_phone(d,PHONE_MIRROR_STOP)==PHONE_PENDING && state==APP_RUNTIME_HOME);
    assert(d->ap && d->hotspot_releasing && d->snapshot.page==SHELL_STOPPING);
    assert(perform_phone(d,PHONE_MIRROR_STOP)==PHONE_PENDING);
    d->release_fails=false;
    close_home_hotspot(d,d->hotspot_release_error,d->hotspot_return_home);
    assert(perform_phone(d,PHONE_MIRROR_STOP)==PHONE_DONE && d->snapshot.page==SHELL_HOME);
    assert(!d->ap && !d->hotspot_releasing && !d->snapshot.hotspot_password[0]);
    d->ap=true;
    strcpy(d->app_id,"hourglass");
    finish_app_close(d,SHELL_ERROR_NONE);
    assert(d->ap && d->snapshot.page==SHELL_HOME);
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="mosaico-phone-control-") as directory:
    source = Path(directory) / "check.c"
    binary = source.with_suffix("")
    source.write_text(enums + queue_types + actions + harness + hotspot + dispatcher + queue_submit + checks)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("Phone control protects recording and installation, drains the foreground app and opens the selected app.")
print("The desktop queue accepts Bluetooth settings commands and rejects out-of-range actions.")
print("The desktop hotspot button opens settings, where the manual toggle controls the hotspot.")
