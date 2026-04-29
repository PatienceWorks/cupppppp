#ifndef SERVO_DRIVER_H
#define SERVO_DRIVER_H

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct {
    gpio_num_t signal_gpio;
    uint32_t timebase_resolution_hz;
    uint32_t period_us;
    uint32_t min_pulse_us;
    uint32_t max_pulse_us;
    uint32_t max_angle_deg;
} servo_driver_config_t;

esp_err_t servo_driver_init(const servo_driver_config_t *config);
esp_err_t servo_driver_set_angle(uint32_t angle_deg);

#endif /* SERVO_DRIVER_H */
