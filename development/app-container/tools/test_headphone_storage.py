"""Verify persisted headphones can be displayed after a restart."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
owner = root / "projects/mosaico_shell/components/app_headphones"
source = (owner / "app_headphones.c").read_text()
storage = source[source.index("static unsigned find_device("):source.index("static void fail(")]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "app_headphones_state.h"
#define ADDRESS_LEN APP_HEADPHONES_ADDRESS_BYTES
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
#define ESP_LOGW(...) ((void)0)
enum { ESP_OK, ESP_ERR_NOT_FOUND, NVS_READONLY, NVS_READWRITE };
typedef int esp_err_t;
typedef int nvs_handle_t;
typedef uint8_t esp_bd_addr_t[ADDRESS_LEN];
static const char *STORAGE_NAMESPACE="bt_headphones",*STORAGE_KEY="devices_v1";
static struct {
    unsigned lock, saved_count, count;
    bool saved_dirty;
    uint8_t peer[ADDRESS_LEN];
    app_headphones_device_t saved[APP_HEADPHONES_MAX_RESULTS],discovered[APP_HEADPHONES_MAX_RESULTS];
} service;
static uint8_t blob[sizeof(service.saved)];
static size_t blob_size;
static unsigned writes;
static int nvs_open(const char *ns,int mode,nvs_handle_t *h)
{assert(ns==STORAGE_NAMESPACE);*h=mode;return ESP_OK;}
static int nvs_get_blob(nvs_handle_t h,const char *key,void *out,size_t *size)
{
    assert(h==NVS_READONLY && key==STORAGE_KEY && *size>=blob_size);
    if(!blob_size)return ESP_ERR_NOT_FOUND;
    memcpy(out,blob,blob_size);*size=blob_size;return ESP_OK;
}
static int nvs_set_blob(nvs_handle_t h,const char *key,const void *data,size_t size)
{assert(h==NVS_READWRITE && key==STORAGE_KEY && size<=sizeof(blob));memcpy(blob,data,size);blob_size=size;return ESP_OK;}
static int nvs_commit(nvs_handle_t h){assert(h==NVS_READWRITE);++writes;return ESP_OK;}
static void nvs_close(nvs_handle_t h){(void)h;}
static int esp_bt_gap_get_bond_device_list(int *count,esp_bd_addr_t *devices)
{
    assert(*count>=1);*count=1;memset(devices[0],0,ADDRESS_LEN);devices[0][5]=1;
    return ESP_OK;
}
'''
checks = r'''
int main(void)
{
    restore_devices();
    assert(service.count==1 && service.discovered[0].address[5]==1);
    service.peer[5]=2;
    service.discovered[1].address[5]=2;
    strcpy(service.discovered[1].name,"Test Headphones");
    service.count=2;
    remember_peer();app_headphones_flush_devices();
    assert(writes==1);
    remember_peer();app_headphones_flush_devices();
    assert(writes==1); /* reconnecting the same peer does not rewrite storage */
    memset(&service,0,sizeof(service));
    restore_devices();
    assert(service.saved_count==2 && service.count==2 && service.discovered[1].address[5]==2);
    assert(!strcmp(service.discovered[1].name,"Test Headphones"));
}
'''
with tempfile.TemporaryDirectory(prefix="mosaico-headphone-storage-") as directory:
    test = Path(directory) / "check.c"
    binary = test.with_suffix("")
    test.write_text(harness + storage + checks)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(owner / "include"),
                    str(test), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("Headphone storage restores old bonds and saved names after restart.")
