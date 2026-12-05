/* Container-only SPI policy. BSP defaults and the original standalone mirror
 * stay unchanged. GSP TE mode always submits an aligned full-screen compose
 * buffer, so use the pinned S31 driver's supported direct PSRAM DMA path rather
 * than allocating a full frame's worth of internal staging chunks. */
#include "bsp/esp_mosaico.h"
#include "driver/spi_master.h"
#include "esp_lcd_io_spi.h"
#include "esp_log.h"
#include "sdkconfig.h"

#if !CONFIG_IDF_TARGET_ESP32S31 || !CONFIG_SPIRAM
#error "Container display DMA policy requires the pinned S31 PSRAM target"
#endif
enum { FULL_FRAME_BYTES=BSP_LCD_H_RES*BSP_LCD_V_RES*2, LCD_QUEUE_DEPTH=2 };
_Static_assert(sizeof(spi_bus_config_t)<=128,"Review startup stack if SPI config grows");
_Static_assert(sizeof(esp_lcd_panel_io_spi_config_t)<=128,"Review startup stack if panel config grows");
esp_err_t __real_spi_bus_initialize(spi_host_device_t,const spi_bus_config_t *,spi_dma_chan_t);
esp_err_t __real_esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t,
    const esp_lcd_panel_io_spi_config_t *,esp_lcd_panel_io_handle_t *);

esp_err_t __wrap_spi_bus_initialize(spi_host_device_t host,const spi_bus_config_t *config,spi_dma_chan_t dma)
{
    if(host!=BSP_LCD_SPI_HOST || !config)return __real_spi_bus_initialize(host,config,dma);
    spi_bus_config_t adjusted=*config;
    adjusted.max_transfer_sz=FULL_FRAME_BYTES;
    ESP_LOGI("display_budget","LCD full-frame DMA budget=%u bytes",FULL_FRAME_BYTES);
    return __real_spi_bus_initialize(host,&adjusted,dma);
}
esp_err_t __wrap_esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t bus,
    const esp_lcd_panel_io_spi_config_t *config,esp_lcd_panel_io_handle_t *out)
{
    if(bus!=BSP_LCD_SPI_HOST || !config || config->cs_gpio_num!=BSP_LCD_CS)
        return __real_esp_lcd_new_panel_io_spi(bus,config,out);
    esp_lcd_panel_io_spi_config_t adjusted=*config;
    adjusted.trans_queue_depth=LCD_QUEUE_DEPTH;
    adjusted.flags.psram_dma_direct=true;
    ESP_LOGI("display_budget","LCD direct PSRAM DMA, queue=%u",LCD_QUEUE_DEPTH);
    return __real_esp_lcd_new_panel_io_spi(bus,&adjusted,out);
}
