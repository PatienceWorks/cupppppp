#include "posture_display_service.h"

#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "heart_rate_service.h"
#include "posture_service.h"
#include "ssd1306_oled_driver.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POSTURE_DISPLAY_TASK_NAME           "posture_display"
#define POSTURE_DISPLAY_TASK_STACK_SIZE     4096U
#define POSTURE_DISPLAY_TASK_PRIORITY       4U
#define POSTURE_DISPLAY_UPDATE_MS           200U
#define POSTURE_DISPLAY_LINE_COUNT          1U
#define POSTURE_DISPLAY_LINE_BUFFER_SIZE    16U
#define POSTURE_DISPLAY_VALUE_X             24U
#define POSTURE_DISPLAY_HEART_RATE_STALE_US 5000000LL
#define POSTURE_DISPLAY_SENSOR_STALE_US     5000000LL
#define POSTURE_DISPLAY_RESULT_HOLD_US      5000000LL
#define POSTURE_DISPLAY_MIN_CONFIDENCE      55U

static const char *TAG = "posture_display";

static const ssd1306_oled_driver_config_t s_oled_driver_config = {
    .i2c_port = BOARD_OLED_I2C_PORT,
    .scl_gpio = BOARD_OLED_I2C_SCL_GPIO,
    .sda_gpio = BOARD_OLED_I2C_SDA_GPIO,
    .clock_hz = BOARD_OLED_I2C_CLOCK_HZ,
    .device_address = BOARD_OLED_I2C_ADDRESS,
    .width = BOARD_OLED_WIDTH,
    .height = BOARD_OLED_HEIGHT,
};

static bool s_is_initialized = false;
static bool s_is_started = false;
static char s_last_rendered_lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE];
static bool s_has_rendered_content = false;
static float s_last_stable_bpm = 0.0f;
static int64_t s_last_stable_bpm_timestamp_us = 0;

static bool posture_display_service_is_heart_rate_fresh(const heart_rate_service_data_t *heart_rate_data)
{
    if ((heart_rate_data == NULL) ||
        !heart_rate_data->finger_present ||
        !heart_rate_data->has_heart_rate ||
        (heart_rate_data->stable_bpm <= 0.0f) ||
        (heart_rate_data->signal_quality < HEART_RATE_SIGNAL_QUALITY_FAIR) ||
        (heart_rate_data->confidence_percent < POSTURE_DISPLAY_MIN_CONFIDENCE) ||
        (heart_rate_data->sample_timestamp_us <= 0)) {
        return false;
    }

    return (esp_timer_get_time() - heart_rate_data->sample_timestamp_us) <= POSTURE_DISPLAY_HEART_RATE_STALE_US;
}

static bool posture_display_service_is_heart_rate_collecting(const heart_rate_service_data_t *heart_rate_data)
{
    if (heart_rate_data == NULL) {
        return false;
    }

    return heart_rate_data->finger_present &&
        ((heart_rate_data->stable_bpm <= 0.0f) ||
         (heart_rate_data->signal_quality < HEART_RATE_SIGNAL_QUALITY_FAIR) ||
         (heart_rate_data->confidence_percent < POSTURE_DISPLAY_MIN_CONFIDENCE));
}

static bool posture_display_service_can_show_last_result(const heart_rate_service_data_t *heart_rate_data)
{
    if ((heart_rate_data == NULL) ||
        !heart_rate_data->finger_present ||
        !heart_rate_data->has_heart_rate ||
        (s_last_stable_bpm <= 0.0f) ||
        (s_last_stable_bpm_timestamp_us <= 0) ||
        (heart_rate_data->sample_timestamp_us <= 0)) {
        return false;
    }

    if ((esp_timer_get_time() - heart_rate_data->sample_timestamp_us) > POSTURE_DISPLAY_SENSOR_STALE_US) {
        return false;
    }

    if ((esp_timer_get_time() - s_last_stable_bpm_timestamp_us) > POSTURE_DISPLAY_RESULT_HOLD_US) {
        return false;
    }

    if (heart_rate_data->signal_quality < HEART_RATE_SIGNAL_QUALITY_FAIR) {
        return false;
    }

    if (heart_rate_data->confidence_percent < POSTURE_DISPLAY_MIN_CONFIDENCE) {
        return false;
    }

    return true;
}

static esp_err_t posture_display_service_render_lines(const char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    static const uint8_t s_pages[POSTURE_DISPLAY_LINE_COUNT] = { 3U };
    uint32_t index = 0U;

    ESP_ERROR_CHECK(ssd1306_oled_driver_clear());

    for (index = 0U; index < POSTURE_DISPLAY_LINE_COUNT; index++) {
        ESP_ERROR_CHECK(ssd1306_oled_driver_draw_string(POSTURE_DISPLAY_VALUE_X, s_pages[index], lines[index]));
    }

    ESP_ERROR_CHECK(ssd1306_oled_driver_refresh());
    return ESP_OK;
}

static bool posture_display_service_lines_changed(
    const char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    uint32_t index = 0U;

    if (!s_has_rendered_content) {
        return true;
    }

    for (index = 0U; index < POSTURE_DISPLAY_LINE_COUNT; index++) {
        if (strncmp(
                s_last_rendered_lines[index],
                lines[index],
                POSTURE_DISPLAY_LINE_BUFFER_SIZE) != 0) {
            return true;
        }
    }

    return false;
}

static void posture_display_service_cache_lines(
    const char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    uint32_t index = 0U;

    for (index = 0U; index < POSTURE_DISPLAY_LINE_COUNT; index++) {
        strncpy(
            s_last_rendered_lines[index],
            lines[index],
            POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U);
        s_last_rendered_lines[index][POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U] = '\0';
    }

    s_has_rendered_content = true;
    ESP_LOGI(TAG, "OLED line: %s", lines[0]);
}

static esp_err_t posture_display_service_update_screen(
    const char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    if (!posture_display_service_lines_changed(lines)) {
        return ESP_OK;
    }

    ESP_ERROR_CHECK(posture_display_service_render_lines(lines));
    posture_display_service_cache_lines(lines);
    return ESP_OK;
}

static void posture_display_service_format_waiting_lines(
    char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    strncpy(lines[0], "WAIT", POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U);
    lines[0][POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U] = '\0';
}

static void posture_display_service_format_heart_rate_line(
    const heart_rate_service_data_t *heart_rate_data,
    char lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE])
{
    if (posture_display_service_is_heart_rate_fresh(heart_rate_data)) {
        s_last_stable_bpm = heart_rate_data->stable_bpm;
        s_last_stable_bpm_timestamp_us = heart_rate_data->sample_timestamp_us;
        snprintf(lines[0], POSTURE_DISPLAY_LINE_BUFFER_SIZE, "%5.1f", heart_rate_data->stable_bpm);
        return;
    }

    if (posture_display_service_can_show_last_result(heart_rate_data)) {
        snprintf(lines[0], POSTURE_DISPLAY_LINE_BUFFER_SIZE, "%5.1f", s_last_stable_bpm);
        return;
    }

    if (posture_display_service_is_heart_rate_collecting(heart_rate_data)) {
        strncpy(lines[0], "SCAN", POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U);
        lines[0][POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U] = '\0';
        return;
    }

    strncpy(lines[0], "WAIT", POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U);
    lines[0][POSTURE_DISPLAY_LINE_BUFFER_SIZE - 1U] = '\0';
    s_last_stable_bpm = 0.0f;
    s_last_stable_bpm_timestamp_us = 0;
}

static void posture_display_service_task(void *pv_parameters)
{
    (void)pv_parameters;

    while (1) {
        char display_lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE] = { { 0 } };
        heart_rate_service_data_t heart_rate_data = { 0 };
        esp_err_t heart_rate_ret = heart_rate_service_get_data(&heart_rate_data);

        posture_display_service_format_waiting_lines(display_lines);
        if (heart_rate_ret == ESP_OK) {
            posture_display_service_format_heart_rate_line(&heart_rate_data, display_lines);
        }

        ESP_ERROR_CHECK(posture_display_service_update_screen(display_lines));

        vTaskDelay(pdMS_TO_TICKS(POSTURE_DISPLAY_UPDATE_MS));
    }
}

esp_err_t posture_display_service_init(void)
{
    esp_err_t ret = ESP_OK;

    if (s_is_initialized) {
        ESP_LOGW(TAG, "posture display service already initialized");
        return ESP_OK;
    }

    ret = ssd1306_oled_driver_init(&s_oled_driver_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ssd1306_oled_driver_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = ssd1306_oled_driver_clear();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ssd1306_oled_driver_clear failed: %s", esp_err_to_name(ret));
        return ret;
    }

    memset(s_last_rendered_lines, 0, sizeof(s_last_rendered_lines));
    s_has_rendered_content = false;
    s_last_stable_bpm = 0.0f;
    s_last_stable_bpm_timestamp_us = 0;

    {
        char display_lines[POSTURE_DISPLAY_LINE_COUNT][POSTURE_DISPLAY_LINE_BUFFER_SIZE] = { { 0 } };

        posture_display_service_format_waiting_lines(display_lines);
        ret = posture_display_service_update_screen(display_lines);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "posture_display_service_update_screen failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(TAG, "posture display service initialized");
    return ESP_OK;
}

esp_err_t posture_display_service_start(void)
{
    BaseType_t task_created = pdFALSE;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_is_started) {
        ESP_LOGW(TAG, "posture display service already started");
        return ESP_OK;
    }

    task_created = xTaskCreate(
        posture_display_service_task,
        POSTURE_DISPLAY_TASK_NAME,
        POSTURE_DISPLAY_TASK_STACK_SIZE,
        NULL,
        POSTURE_DISPLAY_TASK_PRIORITY,
        NULL);
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate failed");
        return ESP_FAIL;
    }

    s_is_started = true;
    ESP_LOGI(TAG, "posture display service started");
    return ESP_OK;
}
