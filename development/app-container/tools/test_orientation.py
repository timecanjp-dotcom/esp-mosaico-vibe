"""Production gravity filter and display owner with explicit hardware fakes."""
from pathlib import Path
import os
import subprocess
import tempfile

HERE=Path(__file__).resolve().parents[1]
COMPONENT=HERE.parents[1]/'projects/mosaico_shell/components/app_orientation'
with tempfile.TemporaryDirectory() as directory:
    root=Path(directory)
    def run(sources,name,stubs=False):
        binary=root/name
        subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
            '-I',str(root),'-I',str(COMPONENT/'include'),*[str(s) for s in sources],'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))
    run([COMPONENT/'orientation_filter.c',HERE/'tests/test_orientation.c'],'filter')
    # Use the pinned BSP's actual rotation matrices, independently of the
    # classifier's enum expectations. The drawn UP vector must align with
    # resting acceleration in all four poses; reversing 90/270 fails this test.
    bsp=(HERE.parents[1]/'submodule/esp-mosaico-bsp/components/esp-mosaico-bsp/onboard/display.c').read_text()
    matrices=bsp[bsp.index('typedef struct {\n    int8_t m00;'):bsp.index('static void compose_orientation')]
    geometry=root/'geometry.c'
    geometry.write_text('''#include "orientation_filter.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef int bsp_display_rotation_t;
enum { BSP_DISPLAY_ROTATE_0=0, BSP_DISPLAY_ROTATE_90=90,
       BSP_DISPLAY_ROTATE_180=180, BSP_DISPLAY_ROTATE_270=270 };
'''+matrices+'''
int main(void) {
    const float poses[4][2]={{0,-1},{1,0},{0,1},{-1,0}};
    for(unsigned i=0;i<4;++i) {
        orientation_filter_t s={0};unsigned angle=999;
        for(unsigned t=0;t<=1000;t+=50)
            (void)orientation_filter_update(&s,poses[i][0],poses[i][1],0,t,&angle);
        orientation_matrix_t m=matrix_from_rotation((int)angle);
        float dot=-m.m01*poses[i][0]-m.m11*poses[i][1];
        if(dot!=1)fprintf(stderr,"BSP up mismatch pose=%u angle=%u dot=%.0f\\n",i,angle,(double)dot);
        assert(dot==1);
    }
    puts("Pinned BSP geometry: displayed UP matches gravity in all four poses");
}
''')
    run([COMPONENT/'orientation_filter.c',geometry],'geometry')
    (root/'types.h').write_text('''#pragma once
#include <stdint.h>
typedef void *esp_gsp_handle_t;
typedef int esp_err_t;
typedef int bsp_display_rotation_t;
enum { ESP_OK=0, ESP_FAIL=-1, ESP_ERR_INVALID_ARG=1, ESP_ERR_NO_MEM=2, ESP_ERR_INVALID_STATE=3 };
typedef struct esp_gsp_esp_lcd_pause esp_gsp_esp_lcd_pause_t;
esp_err_t bsp_imu_init(void);
esp_err_t bsp_imu_start(const void *);
esp_err_t bsp_imu_get_accel(float *,float *,float *);
int bsp_display_get_rotation(void);
esp_err_t bsp_display_set_rotation(int);
esp_err_t esp_gsp_esp_lcd_pause(esp_gsp_handle_t,uint32_t,esp_gsp_esp_lcd_pause_t **);
esp_err_t esp_gsp_esp_lcd_resume_paused(esp_gsp_esp_lcd_pause_t *,esp_gsp_handle_t *);
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
''')
    for name in ['esp_gsp.h','esp_err.h','bsp/esp_mosaico.h','esp_gsp_esp_lcd.h','esp_log.h','freertos/FreeRTOS.h']:
        p=root/name;p.parent.mkdir(exist_ok=True);p.write_text('#include "types.h"\n')
    run([COMPONENT/'orientation_filter.c',COMPONENT/'app_orientation.c',HERE/'tests/test_orientation_owner.c'],'owner',True)
