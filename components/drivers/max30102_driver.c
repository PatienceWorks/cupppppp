#include "max30102_driver.h"

#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAX30102_INTERRUPT_STATUS_1         0x00U
#define MAX30102_INTERRUPT_ENABLE_1         0x02U
#define MAX30102_INTERRUPT_ENABLE_2         0x03U
#define MAX30102_FIFO_WRITE_POINTER         0x04U
#define MAX30102_FIFO_OVERFLOW_COUNTER      0x05U
#define MAX30102_FIFO_READ_POINTER          0x06U
#define MAX30102_FIFO_DATA                  0x07U
#define MAX30102_FIFO_CONFIG                0x08U
#define MAX30102_MODE_CONFIG                0x09U
#define MAX30102_SPO2_CONFIG                0x0AU
#define MAX30102_LED1_PULSE_AMPLITUDE       0x0CU
#define MAX30102_LED2_PULSE_AMPLITUDE       0x0DU
#define MAX30102_PILOT_PULSE_AMPLITUDE      0x10U
#define MAX30102_REVISION_ID                0xFEU
#define MAX30102_PART_ID                    0xFFU

#define MAX30102_EXPECTED_PART_ID           0x15U
#define MAX30102_FIFO_POINTER_MASK          0x1FU
#define MAX30102_BYTES_PER_SAMPLE           6U
#define MAX30102_MAX_BATCH_SAMPLES          8U
#define MAX30102_RESET_MASK                 0x40U
#define MAX30102_SAMPLE_RATE_HZ             100U
#define MAX30102_SAMPLE_PERIOD_US           (1000000LL / MAX30102_SAMPLE_RATE_HZ)

static const char *TAG = "max30102_driver";

static max30102_driver_config_t s_max30102_config;
static bool s_is_initialized = false;
static bool s_i2c_port_initialized[I2C_NUM_MAX] = { false };

static esp_err_t max30102_driver_write_register(uint8_t reg_addr, uint8_t value)
{
    uint8_t write_buffer[2] = { reg_addr, value };

    return i2c_master_write_to_device(
        s_max30102_config.i2c_port,
        s_max30102_config.device_address,
        write_buffer,
        sizeof(write_buffer),
        pdMS_TO_TICKS(100));
}

static esp_err_t max30102_driver_read_register(uint8_t reg_addr, uint8_t *value)
{
    if (value == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    return i2c_master_write_read_device(
        s_max30102_config.i2c_port,
        s_max30102_config.device_address,
        &reg_addr,
        sizeof(reg_addr),
        value,
        1U,
        pdMS_TO_TICKS(100));
}

static esp_err_t max30102_driver_read_registers(uint8_t reg_addr, uint8_t *buffer, size_t length)
{
    if ((buffer == NULL) || (length == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    return i2c_master_write_read_device(
        s_max30102_config.i2c_port,
        s_max30102_config.device_address,
        &reg_addr,
        sizeof(reg_addr),
        buffer,
        length,
        pdMS_TO_TICKS(100));
}

static esp_err_t max30102_driver_reset(void)
{
    esp_err_t ret = max30102_driver_write_register(MAX30102_MODE_CONFIG, MAX30102_RESET_MASK);
    uint8_t mode_config = 0U;
    uint32_t retry_count = 0U;

    if (ret != ESP_OK) {
        return ret;
    }

    vTaskDelay(pdMS_TO_TICKS(10));

    for (retry_count = 0U; retry_count < 10U; retry_count++) {
        ret = max30102_driver_read_register(MAX30102_MODE_CONFIG, &mode_config);
        if (ret != ESP_OK) {
            return ret;
        }

        if ((mode_config & MAX30102_RESET_MASK) == 0U) {
            return ESP_OK;
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }

    return ESP_ERR_TIMEOUT;
}

static esp_err_t max30102_driver_ensure_i2c_ready(const max30102_driver_config_t *config)
{
    i2c_config_t i2c_config = { 0 };
    esp_err_t ret = ESP_OK;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->i2c_port < 0) || (config->i2c_port >= I2C_NUM_MAX)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_i2c_port_initialized[config->i2c_port]) {
        return ESP_OK;
    }

    i2c_config.mode = I2C_MODE_MASTER;
    i2c_config.sda_io_num = config->sda_gpio;
    i2c_config.scl_io_num = config->scl_gpio;
    i2c_config.sda_pullup_en = GPIO_PULLUP_ENABLE;
    i2c_config.scl_pullup_en = GPIO_PULLUP_ENABLE;
    i2c_config.master.clk_speed = config->clock_hz;

    ret = i2c_param_config(config->i2c_port, &i2c_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_param_config failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2c_driver_install(config->i2c_port, I2C_MODE_MASTER, 0, 0, 0);
    if ((ret == ESP_ERR_INVALID_STATE) || (ret == ESP_FAIL)) {
        ESP_LOGW(
            TAG,
            "I2C port %d already active or reusable, install returned %s",
            (int)config->i2c_port,
            esp_err_to_name(ret));
        s_i2c_port_initialized[config->i2c_port] = true;
        return ESP_OK;
    }

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2c_driver_install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_i2c_port_initialized[config->i2c_port] = true;
    return ESP_OK;
}

static esp_err_t max30102_driver_configure_sensor(void)
{
    esp_err_t ret = ESP_OK;

    ret = max30102_driver_write_register(MAX30102_INTERRUPT_ENABLE_1, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_INTERRUPT_ENABLE_2, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_flush_fifo();
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_FIFO_CONFIG, 0x4FU);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_MODE_CONFIG, 0x03U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_SPO2_CONFIG, 0x27U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_LED1_PULSE_AMPLITUDE, 0x3CU);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_LED2_PULSE_AMPLITUDE, 0x3CU);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_PILOT_PULSE_AMPLITUDE, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    return ESP_OK;
}

esp_err_t max30102_driver_init(const max30102_driver_config_t *config)
{
    esp_err_t ret = ESP_OK;
    uint8_t part_id = 0U;
    uint8_t revision_id = 0U;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->clock_hz == 0U) || (config->device_address == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "MAX30102 driver already initialized");
        return ESP_OK;
    }

    s_max30102_config = *config;

    ret = max30102_driver_ensure_i2c_ready(config);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_reset();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "sensor reset failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = max30102_driver_read_register(MAX30102_PART_ID, &part_id);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "read part id failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = max30102_driver_read_register(MAX30102_REVISION_ID, &revision_id);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "read revision id failed: %s", esp_err_to_name(ret));
        return ret;
    }

    if (part_id != MAX30102_EXPECTED_PART_ID) {
        ESP_LOGW(TAG, "unexpected part id 0x%02X, continuing anyway", part_id);
    }

    ret = max30102_driver_configure_sensor();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "sensor configuration failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(
        TAG,
        "MAX30102 initialized on I2C port %d, address 0x%02X, part id 0x%02X, rev 0x%02X",
        (int)config->i2c_port,
        config->device_address,
        part_id,
        revision_id);
    return ESP_OK;
}

esp_err_t max30102_driver_flush_fifo(void)
{
    esp_err_t ret = ESP_OK;

    if (!s_is_initialized && (s_max30102_config.device_address == 0U)) {
        return ESP_ERR_INVALID_STATE;
    }

    ret = max30102_driver_write_register(MAX30102_FIFO_WRITE_POINTER, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_FIFO_OVERFLOW_COUNTER, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = max30102_driver_write_register(MAX30102_FIFO_READ_POINTER, 0x00U);
    if (ret != ESP_OK) {
        return ret;
    }

    return ESP_OK;
}

esp_err_t max30102_driver_read_samples(
    max30102_driver_sample_t *samples,
    size_t max_samples,
    size_t *sample_count)
{
    uint8_t pointer_buffer[3] = { 0 };
    uint8_t raw_buffer[MAX30102_BYTES_PER_SAMPLE * MAX30102_MAX_BATCH_SAMPLES] = { 0 };
    size_t available_samples = 0U;
    size_t samples_to_read = 0U;
    size_t index = 0U;
    int64_t batch_end_timestamp_us = 0;
    int64_t sample_timestamp_us = 0;
    esp_err_t ret = ESP_OK;

    if ((samples == NULL) || (sample_count == NULL) || (max_samples == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    *sample_count = 0U;

    ret = max30102_driver_read_registers(MAX30102_FIFO_WRITE_POINTER, pointer_buffer, sizeof(pointer_buffer));
    if (ret != ESP_OK) {
        return ret;
    }

    available_samples = (pointer_buffer[0] - pointer_buffer[2]) & MAX30102_FIFO_POINTER_MASK;
    if (available_samples == 0U) {
        return ESP_OK;
    }

    samples_to_read = available_samples;
    if (samples_to_read > max_samples) {
        samples_to_read = max_samples;
    }
    if (samples_to_read > MAX30102_MAX_BATCH_SAMPLES) {
        samples_to_read = MAX30102_MAX_BATCH_SAMPLES;
    }

    ret = max30102_driver_read_registers(
        MAX30102_FIFO_DATA,
        raw_buffer,
        samples_to_read * MAX30102_BYTES_PER_SAMPLE);
    if (ret != ESP_OK) {
        return ret;
    }

    batch_end_timestamp_us = esp_timer_get_time();
    sample_timestamp_us = batch_end_timestamp_us -
        ((int64_t)(samples_to_read - 1U) * MAX30102_SAMPLE_PERIOD_US);

    for (index = 0U; index < samples_to_read; index++) {
        size_t offset = index * MAX30102_BYTES_PER_SAMPLE;
        samples[index].red_value =
            ((uint32_t)(raw_buffer[offset] & 0x03U) << 16U) |
            ((uint32_t)raw_buffer[offset + 1U] << 8U) |
            (uint32_t)raw_buffer[offset + 2U];
        samples[index].ir_value =
            ((uint32_t)(raw_buffer[offset + 3U] & 0x03U) << 16U) |
            ((uint32_t)raw_buffer[offset + 4U] << 8U) |
            (uint32_t)raw_buffer[offset + 5U];
        samples[index].timestamp_us = sample_timestamp_us + ((int64_t)index * MAX30102_SAMPLE_PERIOD_US);
    }

    if (available_samples > samples_to_read) {
        ESP_LOGW(
            TAG,
            "FIFO backlog detected: available=%u, processed=%u",
            (unsigned int)available_samples,
            (unsigned int)samples_to_read);
    }

    *sample_count = samples_to_read;
    return ESP_OK;
}
