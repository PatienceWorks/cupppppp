#include "jy61p_port_esp32.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdbool.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "jy61p_port_esp32";

static jy61p_port_esp32_config_t s_port_config;
static bool s_is_initialized = false;

esp_err_t jy61p_port_esp32_init(const jy61p_port_esp32_config_t *config)
{
    uart_config_t uart_config = { 0 };
    esp_err_t ret = ESP_OK;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->baud_rate == 0U) || (config->rx_buffer_size == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "JY61P port already initialized");
        return ESP_OK;
    }

    s_port_config = *config;

    uart_config.baud_rate = (int)config->baud_rate;
    uart_config.data_bits = UART_DATA_8_BITS;
    uart_config.parity = UART_PARITY_DISABLE;
    uart_config.stop_bits = UART_STOP_BITS_1;
    uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart_config.source_clk = UART_SCLK_DEFAULT;

    ret = uart_driver_install(
        config->uart_port,
        (int)config->rx_buffer_size,
        (int)config->tx_buffer_size,
        0,
        NULL,
        0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = uart_param_config(config->uart_port, &uart_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(ret));
        uart_driver_delete(config->uart_port);
        return ret;
    }

    ret = uart_set_pin(
        config->uart_port,
        config->tx_gpio,
        config->rx_gpio,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(ret));
        uart_driver_delete(config->uart_port);
        return ret;
    }

    ret = uart_flush_input(config->uart_port);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "uart_flush_input failed: %s", esp_err_to_name(ret));
        uart_driver_delete(config->uart_port);
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(
        TAG,
        "initialized, uart=%d, tx=%d, rx=%d, baud=%" PRIu32,
        (int)config->uart_port,
        (int)config->tx_gpio,
        (int)config->rx_gpio,
        config->baud_rate);
    return ESP_OK;
}

esp_err_t jy61p_port_esp32_read(uint8_t *buffer, size_t buffer_size, uint32_t timeout_ms, size_t *bytes_read)
{
    int read_result = 0;

    if ((buffer == NULL) || (bytes_read == NULL) || (buffer_size == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    read_result = uart_read_bytes(
        s_port_config.uart_port,
        buffer,
        buffer_size,
        pdMS_TO_TICKS(timeout_ms));
    if (read_result < 0) {
        ESP_LOGE(TAG, "uart_read_bytes failed");
        return ESP_FAIL;
    }

    *bytes_read = (size_t)read_result;
    return ESP_OK;
}

esp_err_t jy61p_port_esp32_write(const uint8_t *buffer, size_t buffer_size)
{
    int bytes_written = 0;

    if ((buffer == NULL) || (buffer_size == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    bytes_written = uart_write_bytes(s_port_config.uart_port, buffer, buffer_size);
    if (bytes_written < 0) {
        ESP_LOGE(TAG, "uart_write_bytes failed");
        return ESP_FAIL;
    }

    if ((size_t)bytes_written != buffer_size) {
        ESP_LOGE(TAG, "uart_write_bytes incomplete, written=%d", bytes_written);
        return ESP_FAIL;
    }

    return uart_wait_tx_done(s_port_config.uart_port, pdMS_TO_TICKS(100));
}

esp_err_t jy61p_port_esp32_set_baud_rate(uint32_t baud_rate)
{
    esp_err_t ret = ESP_OK;

    if (baud_rate == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    ret = uart_set_baudrate(s_port_config.uart_port, baud_rate);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_baudrate failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_port_config.baud_rate = baud_rate;
    return ESP_OK;
}

esp_err_t jy61p_port_esp32_flush_input(void)
{
    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    return uart_flush_input(s_port_config.uart_port);
}

int64_t jy61p_port_esp32_get_time_us(void)
{
    return esp_timer_get_time();
}

void jy61p_port_esp32_delay_ms(uint32_t delay_ms)
{
    vTaskDelay(pdMS_TO_TICKS(delay_ms));
}
