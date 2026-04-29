#ifndef JY61P_DRIVER_H
#define JY61P_DRIVER_H

#include <stdbool.h>
#include <stdint.h>

#include "jy61p_protocol.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"

typedef struct {
    uart_port_t uart_port;
    gpio_num_t tx_gpio;
    gpio_num_t rx_gpio;
    uint32_t baud_rate;
    uint32_t rx_buffer_size;
    uint32_t tx_buffer_size;
} jy61p_driver_config_t;

typedef jy61p_protocol_data_t jy61p_driver_data_t;

esp_err_t jy61p_driver_init(const jy61p_driver_config_t *config);
esp_err_t jy61p_driver_read(jy61p_driver_data_t *data, uint32_t timeout_ms);
esp_err_t jy61p_driver_set_baud_rate(uint32_t baud_rate);
uint32_t jy61p_driver_get_baud_rate(void);
esp_err_t jy61p_driver_configure_output_content(uint16_t output_mask);
esp_err_t jy61p_driver_read_register_block(uint8_t start_register, uint16_t values[4], uint32_t timeout_ms);

#endif /* JY61P_DRIVER_H */
