#ifndef SSD1306_OLED_DRIVER_H
#define SSD1306_OLED_DRIVER_H

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_err.h"

typedef struct {
    i2c_port_t i2c_port;
    gpio_num_t scl_gpio;
    gpio_num_t sda_gpio;
    uint32_t clock_hz;
    uint8_t device_address;
    uint8_t width;
    uint8_t height;
} ssd1306_oled_driver_config_t;

esp_err_t ssd1306_oled_driver_init(const ssd1306_oled_driver_config_t *config);
esp_err_t ssd1306_oled_driver_clear(void);
esp_err_t ssd1306_oled_driver_draw_string(uint8_t x, uint8_t page, const char *text);
esp_err_t ssd1306_oled_driver_refresh(void);

#endif /* SSD1306_OLED_DRIVER_H */
