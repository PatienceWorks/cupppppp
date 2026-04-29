#ifndef MAX30102_DRIVER_H
#define MAX30102_DRIVER_H

#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_err.h"

typedef struct {
    i2c_port_t i2c_port;
    gpio_num_t scl_gpio;
    gpio_num_t sda_gpio;
    gpio_num_t int_gpio;
    uint32_t clock_hz;
    uint8_t device_address;
} max30102_driver_config_t;

typedef struct {
    uint32_t red_value;
    uint32_t ir_value;
    int64_t timestamp_us;
} max30102_driver_sample_t;

esp_err_t max30102_driver_init(const max30102_driver_config_t *config);
esp_err_t max30102_driver_flush_fifo(void);
esp_err_t max30102_driver_read_samples(
    max30102_driver_sample_t *samples,
    size_t max_samples,
    size_t *sample_count);

#endif /* MAX30102_DRIVER_H */
