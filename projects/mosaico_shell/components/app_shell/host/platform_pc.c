#include "app_shell.h"
#include "gsp_sim_bridge.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Explicit simulator fixture, not an installed mirror app or device Wi-Fi. */
static struct {
    app_shell_handle_t ui;
    app_shell_snapshot_t snapshot;
    uint64_t ready_at;
    shell_page_t destination;
    bool fail_start, fail_stop;
    uint32_t exported_revision;
    esp_gsp_handle_t engine;
    uint16_t *video_pixels;
    bool video_shown;
} fixture;
static uint64_t now(void *context) { (void)context; return gsp_sim_bridge_time_ms(); }
static bool open_mirror(void *context)
{
    (void)context;
    if (fixture.snapshot.page!=SHELL_HOME || !fixture.snapshot.mirror_installed) return false;
    fixture.snapshot.page=SHELL_OPENING; ++fixture.snapshot.revision;
    fixture.ready_at=now(NULL)+250; fixture.destination=SHELL_WAITING;
    fprintf(stderr,"shell_sim: opening (simulated app)\n");
    return true;
}
static bool home(void *context)
{
    (void)context;
    if (fixture.snapshot.page==SHELL_HOME) return true;
    if (fixture.snapshot.page>=SHELL_INSTALL) {
        fixture.snapshot.page=SHELL_HOME;fixture.snapshot.error=SHELL_ERROR_NONE;
        ++fixture.snapshot.revision;return true;
    }
    fixture.snapshot.page=SHELL_STOPPING; ++fixture.snapshot.revision;
    fixture.ready_at=now(NULL)+250; fixture.destination=SHELL_HOME;
    fprintf(stderr,"shell_sim: stopping (simulated resource drain)\n");
    return true;
}
static bool manage(void *context,shell_manage_action_t action)
{
    (void)context;
    shell_page_t page=fixture.snapshot.page;
    if (action==SHELL_ADD_APP && page==SHELL_HOME) fixture.snapshot.page=SHELL_INSTALL;
    else if (action==SHELL_NEXT_APP && page==SHELL_HOME && fixture.snapshot.app_count>1)
        strcpy(fixture.snapshot.app_name,!strcmp(fixture.snapshot.app_name,"mirror") ? "another" : "mirror");
    else if (action==SHELL_EDIT_APPS && page==SHELL_HOME && fixture.snapshot.mirror_installed)
        fixture.snapshot.page=SHELL_MANAGE;
    else if (action==SHELL_DELETE_PROMPT && page==SHELL_MANAGE) {
        fixture.snapshot.page=SHELL_DELETE;fixture.snapshot.erase_data=false;
    } else if (action==SHELL_TOGGLE_DATA && page==SHELL_DELETE)
        fixture.snapshot.erase_data=!fixture.snapshot.erase_data;
    else if (action==SHELL_DELETE_CONFIRM && page==SHELL_DELETE) {
        fixture.snapshot.page=SHELL_HOME;--fixture.snapshot.app_count;
        fixture.snapshot.mirror_installed=fixture.snapshot.app_count!=0;
        strcpy(fixture.snapshot.app_name,fixture.snapshot.app_count ? "mirror" : "");
    } else return false;
    ++fixture.snapshot.revision;return true;
}
static bool read_state(void *context, app_shell_snapshot_t *out)
{
    (void)context;
    if (fixture.ready_at && now(NULL)>=fixture.ready_at) {
        fixture.ready_at=0;
        if (fixture.destination==SHELL_WAITING && fixture.fail_start) {
            fixture.snapshot.page=SHELL_HOME; fixture.snapshot.error=SHELL_ERROR_START;
        } else if (fixture.destination==SHELL_HOME && fixture.fail_stop) {
            fixture.snapshot.page=SHELL_STOPPING; fixture.snapshot.error=SHELL_ERROR_STOP;
        } else {
            fixture.snapshot.page=fixture.destination; fixture.snapshot.error=SHELL_ERROR_NONE;
        }
        ++fixture.snapshot.revision;
        fprintf(stderr,"shell_sim: page=%d error=%d\n",fixture.snapshot.page,fixture.snapshot.error);
    }
    *out=fixture.snapshot;
    return true;
}
static void applied(void *context, uint32_t revision, esp_gsp_err_t error)
{
    (void)context;
    const app_shell_snapshot_t *out=&fixture.snapshot;
    if (error!=ESP_GSP_OK || revision!=out->revision) return;
    if (fixture.video_pixels) {
        uint16_t canvas,visible;app_shell_video_bindings(&canvas,&visible);
        if (out->page==SHELL_WAITING && !fixture.video_shown) {
            if (esp_gsp_canvas_try_push(fixture.engine,canvas,fixture.video_pixels,960,NULL,NULL)!=ESP_GSP_OK
                    || esp_gsp_set_visible(fixture.engine,visible,true)!=ESP_GSP_OK) return;
            fixture.video_shown=true;
        } else if (out->page!=SHELL_WAITING && fixture.video_shown) {
            if (esp_gsp_set_visible(fixture.engine,visible,false)!=ESP_GSP_OK
                    || esp_gsp_canvas_stop(fixture.engine,canvas)!=ESP_GSP_OK) return;
            fixture.video_shown=false;
        }
    }
    /* Simulator-only observation. Tests still drive actual pointer input;
     * they never call the business callbacks or mutate bindings directly. */
    const char *path=getenv("MOSAICO_SIM_STATE_FILE");
    if (path && fixture.exported_revision!=out->revision) {
        size_t size=strlen(path)+5;
        char *temporary=malloc(size);
        if (!temporary) return;
        snprintf(temporary,size,"%s.tmp",path);
        FILE *file=fopen(temporary,"w");
        bool saved=false;
        if (file) {
            int written=fprintf(file,"{\"revision\":%u,\"page\":%d,\"error\":%d,\"app_count\":%u,\"installed\":%s,\"erase_data\":%s,\"app_name\":\"%s\"}\n",
                out->revision,out->page,out->error,out->app_count,out->mirror_installed ? "true" : "false",out->erase_data ? "true" : "false",out->app_name);
            int closed=fclose(file);
            if (written>0 && closed==0) saved=rename(temporary,path)==0;
        }
        if (!saved) remove(temporary);
        free(temporary);
        if (!saved) { fprintf(stderr,"shell_sim: could not save applied UI state\n"); return; }
        fixture.exported_revision=out->revision;
    }
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    const char *mode=getenv("MOSAICO_SIM_CASE");
    bool installed=!mode || strcmp(mode,"empty")!=0;
    fixture.snapshot=(app_shell_snapshot_t){.revision=1,.page=SHELL_HOME,.mirror_installed=installed,.app_count=installed ? 1 : 0};
    strcpy(fixture.snapshot.app_name,installed ? "mirror" : "");
    if (mode && !strcmp(mode,"catalog")) fixture.snapshot.app_count=2;
    fixture.fail_start=mode && strcmp(mode,"start-fail")==0;
    fixture.fail_stop=mode && strcmp(mode,"stop-fail")==0;
    fixture.engine=ui;
    if (mode && strcmp(mode,"video")==0) {
        fixture.video_pixels=malloc(480*480*sizeof(uint16_t));
        if (!fixture.video_pixels) return ESP_GSP_ERR_NO_MEM;
        for (unsigned i=0;i<480*480;++i) fixture.video_pixels[i]=0x07e0;
        /* Immutable fixture source is retained until backend process exit:
         * deinit may run before final renderer/canvas teardown. */
    }
    app_shell_platform_t platform={.open_mirror=open_mirror,.return_home=home,.manage=manage,.read=read_state,.time_ms=now,.applied=applied};
    return app_shell_create(ui,&platform,&fixture.ui);
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)ui;
    esp_gsp_err_t err=app_shell_destroy(&fixture.ui);
    fprintf(stderr,"shell_sim: cleanup=%d\n",err);
}
