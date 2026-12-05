"""Check container LCD policy routing and preservation of caller-owned configs."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / 'projects/mosaico_shell/components/app_display/display_dma_budget.c'
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    (root / 'bsp').mkdir()
    (root / 'types.h').write_text('''#pragma once
#include <stdbool.h>
typedef int esp_err_t;
typedef int spi_host_device_t;
typedef int spi_dma_chan_t;
typedef int esp_lcd_spi_bus_handle_t;
typedef void *esp_lcd_panel_io_handle_t;
typedef struct { int max_transfer_sz; int other; } spi_bus_config_t;
typedef struct { int cs_gpio_num; int trans_queue_depth; int other;
    struct { unsigned psram_dma_direct:1; unsigned other:1; } flags;
} esp_lcd_panel_io_spi_config_t;
#define BSP_LCD_SPI_HOST 2
#define BSP_LCD_CS 17
#define BSP_LCD_H_RES 480
#define BSP_LCD_V_RES 480
#define CONFIG_IDF_TARGET_ESP32S31 1
#define CONFIG_SPIRAM 1
#define ESP_LOGI(...) ((void)0)
''')
    for name in ('bsp/esp_mosaico.h', 'driver/spi_master.h', 'esp_lcd_io_spi.h',
                 'esp_log.h', 'sdkconfig.h'):
        path = root / name
        path.parent.mkdir(exist_ok=True)
        path.write_text('#include "types.h"\n')
    test = root / 'test.c'
    test.write_text('''#include "types.h"
#include <assert.h>
#include <stddef.h>
static spi_bus_config_t captured_bus;
static esp_lcd_panel_io_spi_config_t captured_panel;
static int seen_host,seen_dma,seen_bus;
static const void *seen_config;
static void *seen_out;
esp_err_t __real_spi_bus_initialize(int host,const spi_bus_config_t *c,int dma) {
    seen_host=host;seen_dma=dma;seen_config=c;if(c)captured_bus=*c;return 73;
}
esp_err_t __real_esp_lcd_new_panel_io_spi(int bus,const esp_lcd_panel_io_spi_config_t *c,void **out) {
    seen_bus=bus;seen_config=c;seen_out=out;if(c)captured_panel=*c;return 91;
}
esp_err_t __wrap_spi_bus_initialize(int,const spi_bus_config_t *,int);
esp_err_t __wrap_esp_lcd_new_panel_io_spi(int,const esp_lcd_panel_io_spi_config_t *,void **);
int main(void) {
    spi_bus_config_t b={7680,42};
    assert(__wrap_spi_bus_initialize(2,&b,9)==73);
    assert(seen_host==2 && seen_dma==9 && captured_bus.max_transfer_sz==460800);
    assert(captured_bus.other==42 && b.max_transfer_sz==7680);
    assert(__wrap_spi_bus_initialize(1,&b,8)==73 && seen_config==&b);
    assert(captured_bus.max_transfer_sz==7680 && seen_host==1 && seen_dma==8);
    assert(__wrap_spi_bus_initialize(2,NULL,9)==73 && seen_config==NULL);
    void *out=NULL;
    esp_lcd_panel_io_spi_config_t p={17,10,43,{0,1}};
    assert(__wrap_esp_lcd_new_panel_io_spi(2,&p,&out)==91);
    assert(seen_bus==2 && seen_out==&out && captured_panel.trans_queue_depth==2);
    assert(captured_panel.flags.psram_dma_direct && captured_panel.flags.other);
    assert(captured_panel.other==43 && p.trans_queue_depth==10 && !p.flags.psram_dma_direct);
    assert(__wrap_esp_lcd_new_panel_io_spi(1,&p,&out)==91 && seen_config==&p);
    assert(captured_panel.trans_queue_depth==10 && !captured_panel.flags.psram_dma_direct);
    p.cs_gpio_num=18;
    assert(__wrap_esp_lcd_new_panel_io_spi(2,&p,&out)==91 && seen_config==&p);
    assert(__wrap_esp_lcd_new_panel_io_spi(2,NULL,&out)==91 && seen_config==NULL);
}
''')
    binary = root / 'display-test'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-I', str(root),
                    str(SOURCE), str(test), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('LCD DMA routing, config ownership and error forwarding passed')
