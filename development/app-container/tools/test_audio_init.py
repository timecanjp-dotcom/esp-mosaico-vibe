"""Inject I2S setup failures and verify the BSP releases its partial channels."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
bsp = root / "submodule/esp-mosaico-bsp/components/esp-mosaico-bsp/onboard/audio.c"
source = bsp.read_text()
init = source[source.index("esp_err_t bsp_audio_init("):source.index("static esp_codec_dev_handle_t create_codec(")]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, I2S_NUM_0=0, I2S_ROLE_MASTER=0 };
typedef struct { bool claimed, enabled; } channel_t;
typedef channel_t *i2s_chan_handle_t;
typedef struct { bool auto_clear; } i2s_chan_config_t;
typedef struct { int unused; } i2s_std_config_t;
typedef struct { int port; channel_t *tx_handle,*rx_handle; } audio_codec_i2s_cfg_t;
static channel_t tx_chan,rx_chan;
static int step,fail_step,data_iface;
static const int *s_data_if;
#define I2S_CHANNEL_DEFAULT_CONFIG(port,role) {0}
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_RETURN_ON_ERROR(expr,...) do { int r=(expr); if(r) return r; } while(0)
#define ESP_GOTO_ON_ERROR(expr,label,...) do { ret=(expr); if(ret) goto label; } while(0)
#define ESP_GOTO_ON_FALSE(cond,err,label,...) do { if(!(cond)) { ret=(err); goto label; } } while(0)
#define ESP_ERROR_CHECK_WITHOUT_ABORT(expr) assert((expr)==ESP_OK)
#define ESP_LOGI(...) ((void)0)
static void vTaskDelay(int ticks) {(void)ticks;}
static int bsp_power_set_vcc_3v3(bool on) {assert(on);return ESP_OK;}
static int bsp_power_set_codec_3v3(bool on) {assert(on);return ESP_OK;}
static i2s_std_config_t default_i2s_config(void) {return (i2s_std_config_t){0};}
static int i2s_new_channel(const i2s_chan_config_t *cfg,channel_t **tx,channel_t **rx) {
    assert(cfg->auto_clear && !tx_chan.claimed && !rx_chan.claimed);
    *tx=&tx_chan;tx_chan.claimed=true;
    if(++step==fail_step)return ESP_FAIL;
    *rx=&rx_chan;rx_chan.claimed=true;
    return ESP_OK;
}
static int i2s_channel_init_std_mode(channel_t *ch,const i2s_std_config_t *cfg) {
    assert(ch->claimed && cfg);return ++step==fail_step ? ESP_FAIL : ESP_OK;
}
static int i2s_channel_enable(channel_t *ch) {
    if(++step==fail_step)return ESP_FAIL;
    ch->enabled=true;return ESP_OK;
}
static int i2s_channel_disable(channel_t *ch) {
    assert(ch->enabled);ch->enabled=false;return ESP_OK;
}
static int i2s_del_channel(channel_t *ch) {
    assert(ch->claimed && !ch->enabled);ch->claimed=false;return ESP_OK;
}
static const int *audio_codec_new_i2s_data(audio_codec_i2s_cfg_t *cfg) {
    assert(cfg->tx_handle->enabled && cfg->rx_handle->enabled);
    return ++step==fail_step ? NULL : &data_iface;
}
'''
checks = r'''
int main(void) {
    for(fail_step=1;fail_step<=6;++fail_step) {
        step=0;
        assert(bsp_audio_init(NULL)==ESP_FAIL);
        assert(!tx_chan.claimed && !rx_chan.claimed && !s_data_if);
    }
    step=0;
    assert(bsp_audio_init(NULL)==ESP_OK && s_data_if);
    assert(bsp_audio_init(NULL)==ESP_OK && step==6);
}
'''
with tempfile.TemporaryDirectory(prefix="mosaico-audio-init-") as directory:
    test = Path(directory) / "check.c"
    binary = test.with_suffix("")
    test.write_text(harness + init + checks)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", str(test), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("I2S initialization releases partial allocations and can be retried.")
