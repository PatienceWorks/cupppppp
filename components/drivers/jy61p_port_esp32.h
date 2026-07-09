#ifndef JY61P_PORT_ESP32_H
#define JY61P_PORT_ESP32_H

#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"

/*
 * port 层是 JY61P 驱动和 ESP-IDF UART API 之间的适配层。
 *
 * 如果以后把代码移植到别的平台，只需要重写这一层；
 * 上面的 jy61p_driver.c 和 jy61p_protocol.c 可以基本不动。
 */
typedef struct {
    uart_port_t uart_port;
    gpio_num_t tx_gpio;
    gpio_num_t rx_gpio;
    uint32_t baud_rate;
    uint32_t rx_buffer_size;
    uint32_t tx_buffer_size;
} jy61p_port_esp32_config_t;

esp_err_t jy61p_port_esp32_init(const jy61p_port_esp32_config_t *config);
esp_err_t jy61p_port_esp32_read(uint8_t *buffer, size_t buffer_size, uint32_t timeout_ms, size_t *bytes_read);
esp_err_t jy61p_port_esp32_write(const uint8_t *buffer, size_t buffer_size);
esp_err_t jy61p_port_esp32_set_baud_rate(uint32_t baud_rate);
esp_err_t jy61p_port_esp32_flush_input(void);
int64_t jy61p_port_esp32_get_time_us(void);
void jy61p_port_esp32_delay_ms(uint32_t delay_ms);

#endif /* JY61P_PORT_ESP32_H */
