#include "app_orientation.h"
#include "bsp/esp_mosaico.h"
#include "esp_gsp_esp_lcd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

struct esp_gsp_esp_lcd_pause { int lease; };
static struct esp_gsp_esp_lcd_pause token;
static float ax,ay=1,az;
static int init_error,sample_error,pause_error,resume_error,rotation_error;
static bool inject_touch;
static unsigned rotation;
static app_orientation_t *active;
static char calls[128];static unsigned length;
static void call(char value) { assert(length<sizeof(calls)-1);calls[length++]=value;calls[length]=0; }
esp_err_t bsp_imu_init(void) { return init_error; }
esp_err_t bsp_imu_start(const void *c) { (void)c;return ESP_OK; }
esp_err_t bsp_imu_get_accel(float *x,float *y,float *z) { *x=ax;*y=ay;*z=az;return sample_error; }
int bsp_display_get_rotation(void) { return 0; }
esp_err_t bsp_display_set_rotation(int degrees) { call('R');if(!rotation_error)rotation=degrees;return rotation_error; }
esp_err_t esp_gsp_esp_lcd_pause(esp_gsp_handle_t ui,uint32_t timeout,esp_gsp_esp_lcd_pause_t **out) {
    assert(ui==(void*)1 && timeout==500);call('P');
    if(pause_error)return pause_error;
    *out=&token;if(inject_touch)app_orientation_touch(active,true);return ESP_OK;
}
esp_err_t esp_gsp_esp_lcd_resume_paused(esp_gsp_esp_lcd_pause_t *p,esp_gsp_handle_t *ui) {
    assert(p==&token);call('U');if(resume_error)return resume_error;*ui=(void*)1;return ESP_OK;
}
static void ticks(uint64_t start,uint64_t end) { for(uint64_t t=start;t<=end;t+=50)app_orientation_poll(active,t); }
static void clear(void) { length=0;calls[0]=0; }
/* Tests specify screen-frame acceleration; actual BMI input has the board's
 * 180-degree in-plane alignment. Geometry tests separately verify BSP angles. */
static void screen_pose(float x,float y) { ax=-x;ay=-y; }
int main(void) {
    assert(app_orientation_start((void*)1,&active)==ESP_OK);
    ticks(0,500);assert(!length);
    screen_pose(1,0);ticks(550,1600);assert(!strcmp(calls,"PRU") && rotation==270);
    clear();app_orientation_touch(active,true);screen_pose(0,1);
    ticks(1650,2600);assert(!length);
    app_orientation_touch(active,false);app_orientation_poll(active,2650);
    assert(!strcmp(calls,"PRU") && rotation==180);
    clear();inject_touch=true;screen_pose(-1,0);ticks(2700,3600);
    assert(!strcmp(calls,"PU") && rotation==180); /* Finger landed before pause completed. */
    inject_touch=false;app_orientation_touch(active,false);app_orientation_poll(active,3650);
    assert(!strcmp(calls,"PUPRU") && rotation==90);
    clear();pause_error=ESP_FAIL;screen_pose(0,-1);ticks(3700,4600);
    assert(!strcmp(calls,"P") && rotation==90);
    pause_error=0;resume_error=ESP_FAIL;ticks(4650,5700);
    assert(!strcmp(calls,"PPRU") && rotation==0);
    assert(app_orientation_set_ui(active,(void *)2,false)==ESP_ERR_INVALID_STATE);
    clear();ticks(5750,6100);assert(!length); /* No reentrant panel work while paused. */
    resume_error=0;ticks(6150,6800);assert(!strcmp(calls,"U"));
    clear();rotation_error=ESP_FAIL;screen_pose(1,0);ticks(6850,7700);
    assert(!strcmp(calls,"PRU") && rotation==0);
    app_orientation_status_t status;app_orientation_status(active,&status);assert(status.error==ESP_FAIL);
    assert(app_orientation_set_ui(active,NULL,false)==ESP_OK);
    clear();ticks(8000,8500);assert(!length);
    assert(app_orientation_set_ui(active,(void *)1,false)==ESP_OK);
    rotation_error=ESP_OK;sample_error=ESP_FAIL;
    app_orientation_poll(active,9000);app_orientation_status(active,&status);
    assert(!status.sample_valid && status.error==ESP_FAIL);
    sample_error=ESP_OK;
    app_orientation_poll(active,10000);app_orientation_status(active,&status);
    assert(status.sample_valid && status.sample_ms==10000 && status.x_g==ax && status.y_g==ay);
    clear();assert(app_orientation_set_ui(active,(void *)1,true)==ESP_OK);
    screen_pose(-1,0);
    ticks(10050,11000);app_orientation_status(active,&status);
    assert(!length && status.degrees==0 && status.target==0);
    assert(status.sample_valid && status.sample_ms==11000 && status.x_g==ax && status.y_g==ay);
    assert(app_orientation_set_ui(active,(void *)1,false)==ESP_OK);
    ticks(11050,11250);assert(!length);
    ticks(11300,11700);assert(!strcmp(calls,"PRU") && rotation==90);
    init_error=ESP_FAIL;app_orientation_t *disabled=NULL;
    assert(app_orientation_start((void*)1,&disabled)==ESP_OK);
    app_orientation_status(disabled,&status);assert(!status.enabled && status.error==ESP_FAIL);
    clear();app_orientation_poll(disabled,9000);assert(!length);
    puts("Rotation owner: transfer fencing, touch deferral, pause/resume retry and nonfatal IMU failure passed");
}
