"""Run real controller/host ownership tests with explicit hardware fakes."""
from pathlib import Path
import subprocess
import tempfile
import runpy
import sys
APP=Path(__file__).resolve().parents[1]
ROOT=APP.parents[1]
with tempfile.TemporaryDirectory(prefix='light-camera-tests-') as directory:
    profile=runpy.run_path(str(APP/'tools/configure_container_profile.py'))
    config=Path(directory)/'sdkconfig'
    config.write_text('CONFIG_KEEP=y\nCONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_1280X720_15FPS=y\n')
    profile['configure'](config,True);configured=config.read_text()
    assert 'CONFIG_KEEP=y\n' in configured
    assert '# CONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_1280X720_15FPS is not set' in configured
    assert 'CONFIG_CAMERA_SC101IOT_DVP_DEFAULT_FMT_YUV422_640X480_15FPS=y' in configured
    profile['configure'](config,True);assert config.read_text()==configured
    profile['configure'](config,False);assert 'CONFIG_ESP_GSP_ENABLE_JPEG=y' in config.read_text()
    source=(ROOT/'projects/mosaico_shell/components/app_platform/app_platform.c').read_text()
    callbacks=source[source.index('static void clicked('):source.index('static int consumer_key(')]
    screen_poll=source[source.index('void app_platform_poll_screen('):source.index('static uint64_t time_us(')]
    button_test=Path(directory)/'buttons.c';button_binary=Path(directory)/'buttons'
    button_test.write_text('''#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include "mosaico_platform_v1.h"
#include "mosaico_media_v1.h"
typedef int esp_err_t;
enum {ESP_OK=0,APP_DISPLAY_BLANK_BUTTON=1};
typedef struct {
 atomic_uint input,app_actions;
 atomic_bool screen_toggle;
 bool motion_screen_blank;
 bool (*return_home)(void *);
 void *ui_owner;
} app_platform_t;
static bool panel_blank;
static unsigned changes;
static bool app_display_blank_get(int reason){assert(reason==APP_DISPLAY_BLANK_BUTTON);return panel_blank;}
static int app_display_blank_set(int reason,bool blank){
 assert(reason==APP_DISPLAY_BLANK_BUTTON);panel_blank=blank;++changes;return ESP_OK;
}
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
'''+callbacks+screen_poll+'''
int main(void) {
 app_platform_t p={0};clicked(0,&p);assert(atomic_exchange(&p.screen_toggle,false) && input_events(&p)==0);
 double_clicked(0,&p);assert(input_events(&p)==MOSAICO_INPUT_DOUBLE_CLICK);
 clicked(0,&p);double_clicked(0,&p);assert(atomic_exchange(&p.screen_toggle,false) && input_events(&p)==MOSAICO_INPUT_DOUBLE_CLICK);
 filter_clicked(0,&p);assert(atomic_exchange(&p.app_actions,0)==MOSAICO_ACTION_FILTER && input_events(&p)==0);
 clicked(0,&p);app_platform_poll_screen(&p,false);
 app_platform_poll_screen(&p,true);assert(!panel_blank && changes==0);
 clicked(0,&p);app_platform_poll_screen(&p,true);assert(panel_blank && changes==1);
 clicked(0,&p);app_platform_poll_screen(&p,true);assert(!panel_blank && changes==2);
 return 0;
}
''')
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I'+str(ROOT/'development/app-container/sdk'),str(button_test),'-o',str(button_binary)],check=True)
    subprocess.run([str(button_binary)],check=True)
    print('Real AI/BOOT callbacks: screen toggle, double-click, filter and atomic consumption passed')
    ui=Path(directory)/'ui'
    runpy.run_path(str(APP/'tools/prepare_ui.py'))['compile_scene'](ui)
    common=['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',
        '-I'+str(ROOT/'development/app-container/sdk'),'-I'+str(APP/'components/app_camera/include'),
        '-I'+str(APP/'tests'),'-I'+str(ui),'-I'+str(ROOT/'projects/mosaico_shell/components/app_platform/private')]
    share=ROOT/'projects/mosaico_shell/components/app_photo_share'
    recorder=ROOT/'development/app-container/recorder'
    photo_sources=['-I'+str(share/'include'),'-I'+str(recorder),
                   str(share/'photo_share.c'),str(recorder/'recorder_filename.c')]
    cases={
        'pixels':([str(ROOT/'development/app-container/tests/test_platform_pixels.c')],[]),
        'camera':(['tests/test_camera.c','components/app_camera/app_camera.c',
                   'components/app_camera/camera_filter.c','components/app_camera/app_camera_ui.c','main/container_main.c'],[]),
        'host':(['tests/test_camera_host.c'],photo_sources+['-DMOSAICO_CAMERA_HOST_TEST',
                str(ROOT/'projects/mosaico_shell/components/app_platform/platform_camera.c'),
                str(ROOT/'projects/mosaico_shell/components/app_platform/camera_sound.c')])}
    for name,(sources,flags) in cases.items():
        binary=Path(directory)/name
        subprocess.run(common+flags+[str(APP/source) for source in sources]+['-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)

    binary=Path(directory)/'ui-host'
    subprocess.run(common+['-DMOSAICO_UI_HOST_TEST','-I'+str(ROOT/'development/app-container/tests'),
        str(ROOT/'development/app-container/tests/test_platform_ui.c'),
        str(ROOT/'projects/mosaico_shell/components/app_platform/platform_ui.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

    binary=Path(directory)/'share'
    subprocess.run(common+photo_sources+['-I'+str(share/'third_party'),
        str(APP/'tests/test_photo_share.c'),str(share/'photo_qr.c'),
        str(share/'third_party/qrcodegen.c'),'-o',str(binary)],check=True)
    subprocess.run([str(binary),str(Path(directory)/'photos')],check=True)

    binary=Path(directory)/'share-host'
    subprocess.run(common+photo_sources+['-DMOSAICO_SHARE_HOST_TEST','-I'+str(share/'third_party'),
        str(APP/'tests/test_photo_share_host.c'),
        str(ROOT/'projects/mosaico_shell/components/app_platform/platform_photo_share.c'),
        str(share/'photo_qr.c'),str(share/'third_party/qrcodegen.c'),
        '-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

with tempfile.TemporaryDirectory(prefix='camera-review-tests-') as directory:
    binary=Path(directory)/'review'
    subprocess.run(common+photo_sources+['-DMOSAICO_REVIEW_HOST_TEST',
        str(APP/'tests/test_photo_review.c'),
        str(ROOT/'projects/mosaico_shell/components/app_platform/platform_photo_review.c'),
        '-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)

runpy.run_path(str(ROOT/'development/app-container/tools/test_desktop_control.py'),run_name='__main__')
runpy.run_path(str(ROOT/'development/app-container/tools/test_platform_image.py'),run_name='__main__')
if sys.platform=='darwin':
    with tempfile.TemporaryDirectory(prefix='native-camera-jpeg-') as directory:
        binary=Path(directory)/'jpeg'
        subprocess.run(common+[str(APP/'tests/test_native_jpeg.c'),
            str(APP/'components/app_camera/host/native_jpeg.c'),'-framework','CoreGraphics',
            '-framework','ImageIO','-framework','CoreFoundation','-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)
    print('Native JPEG round-trip: top/bottom and RGB preserved')
