#ifndef ST7735_TFT_DRIVER_H
#define ST7735_TFT_DRIVER_H

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

/*
 * ST7735 TFT driver 是新的 1.8 寸 128x160 SPI 彩屏驱动。
 *
 * 它提供的接口故意很简单：init -> clear/draw_string -> refresh。
 * 初学时先记住：draw_string 只是改内存里的 framebuffer，
 * refresh 才会真正通过 SPI 把整屏像素送到 TFT 控制器。
 */
typedef struct {
    /* 使用 ESP32-S3 的哪一个 SPI 主机，本项目是 SPI2_HOST。 */
    spi_host_device_t spi_host;
    /* SPI 时钟线。 */
    gpio_num_t sclk_gpio;
    /* SPI 主机输出线，写屏幕数据用；本屏不需要 MISO。 */
    gpio_num_t mosi_gpio;
    /* 片选线，低电平时选中 TFT。 */
    gpio_num_t cs_gpio;
    /* Data/Command 选择线：0 表示命令，1 表示像素/参数数据。 */
    gpio_num_t dc_gpio;
    /* 复位线，没有接也可以配置为 GPIO_NUM_NC。 */
    gpio_num_t rst_gpio;
    /* 背光控制线，没有接也可以配置为 GPIO_NUM_NC。 */
    gpio_num_t bl_gpio;
    /* SPI 时钟频率。线比较长或屏幕花屏时可适当降低。 */
    uint32_t clock_hz;
    /* 当前驱动固定支持 128x160。 */
    uint16_t width;
    uint16_t height;
    /* 不同 ST7735 模块的显存起点可能有偏移，显示错位时调整这里。 */
    uint8_t x_offset;
    uint8_t y_offset;
    /* 控制屏幕扫描方向和 RGB/BGR 顺序。 */
    uint8_t madctl;
    /* 背光有效电平，常见模块为 1。 */
    uint8_t backlight_active_level;
} st7735_tft_driver_config_t;

/* 初始化 GPIO、SPI 总线和 ST7735 控制器寄存器。 */
esp_err_t st7735_tft_driver_init(const st7735_tft_driver_config_t *config);

/* 清空内存 framebuffer，不会立刻改屏幕，需要再调用 refresh。 */
esp_err_t st7735_tft_driver_clear(void);

/* 在指定页写 ASCII 字符串；page 是按 16 像素高的文本行编号。 */
esp_err_t st7735_tft_driver_draw_string(uint16_t x, uint8_t page, const char *text);

/* 把 framebuffer 通过 SPI 发送到屏幕。 */
esp_err_t st7735_tft_driver_refresh(void);

#endif /* ST7735_TFT_DRIVER_H */
