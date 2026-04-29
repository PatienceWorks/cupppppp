#include "ssd1306_oled_driver.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"

#define SSD1306_CONTROL_COMMAND             0x00U
#define SSD1306_CONTROL_DATA                0x40U
#define SSD1306_PAGE_COUNT                  8U
#define SSD1306_BUFFER_SIZE                 1024U
#define SSD1306_CHAR_WIDTH                  6U
#define SSD1306_GLYPH_WIDTH                 5U
#define SSD1306_PRIMARY_I2C_ADDRESS         0x3CU
#define SSD1306_SECONDARY_I2C_ADDRESS       0x3DU

static const char *TAG = "ssd1306_driver";

static ssd1306_oled_driver_config_t s_oled_config;
static bool s_is_initialized = false;
static uint8_t s_oled_buffer[SSD1306_BUFFER_SIZE];
static bool s_i2c_port_initialized[I2C_NUM_MAX] = { false };

static esp_err_t ssd1306_oled_driver_write_command(uint8_t command);
static esp_err_t ssd1306_oled_driver_write_data(const uint8_t *data, size_t length);

static esp_err_t ssd1306_oled_driver_run_init_sequence(void)
{
    esp_err_t ret = ESP_OK;
    const uint8_t init_commands[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0x7F, 0xD9, 0xF1, 0xDB, 0x20, 0xA4, 0xA6,
        0x2E, 0xAF
    };
    size_t index = 0U;

    for (index = 0U; index < sizeof(init_commands); index++) {
        ret = ssd1306_oled_driver_write_command(init_commands[index]);
        if (ret != ESP_OK) {
            return ret;
        }
    }

    return ESP_OK;
}

static esp_err_t ssd1306_oled_driver_write_command(uint8_t command)
{
    uint8_t write_buffer[2] = { SSD1306_CONTROL_COMMAND, command };

    return i2c_master_write_to_device(
        s_oled_config.i2c_port,
        s_oled_config.device_address,
        write_buffer,
        sizeof(write_buffer),
        pdMS_TO_TICKS(100));
}

static esp_err_t ssd1306_oled_driver_write_data(const uint8_t *data, size_t length)
{
    uint8_t write_buffer[17] = { 0 };
    size_t offset = 0U;

    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    write_buffer[0] = SSD1306_CONTROL_DATA;
    while (offset < length) {
        size_t chunk_size = length - offset;
        if (chunk_size > 16U) {
            chunk_size = 16U;
        }

        memcpy(&write_buffer[1], &data[offset], chunk_size);
        esp_err_t ret = i2c_master_write_to_device(
            s_oled_config.i2c_port,
            s_oled_config.device_address,
            write_buffer,
            chunk_size + 1U,
            pdMS_TO_TICKS(100));
        if (ret != ESP_OK) {
            return ret;
        }
        offset += chunk_size;
    }

    return ESP_OK;
}

static esp_err_t ssd1306_oled_driver_ensure_i2c_ready(const ssd1306_oled_driver_config_t *config)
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

static const uint8_t *ssd1306_oled_driver_get_glyph(char character)
{
    static const uint8_t glyph_space[SSD1306_GLYPH_WIDTH] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const uint8_t glyph_minus[SSD1306_GLYPH_WIDTH] = { 0x08, 0x08, 0x08, 0x08, 0x08 };
    static const uint8_t glyph_dot[SSD1306_GLYPH_WIDTH] = { 0x00, 0x00, 0x60, 0x60, 0x00 };
    static const uint8_t glyph_0[SSD1306_GLYPH_WIDTH] = { 0x3E, 0x51, 0x49, 0x45, 0x3E };
    static const uint8_t glyph_1[SSD1306_GLYPH_WIDTH] = { 0x00, 0x42, 0x7F, 0x40, 0x00 };
    static const uint8_t glyph_2[SSD1306_GLYPH_WIDTH] = { 0x42, 0x61, 0x51, 0x49, 0x46 };
    static const uint8_t glyph_3[SSD1306_GLYPH_WIDTH] = { 0x21, 0x41, 0x45, 0x4B, 0x31 };
    static const uint8_t glyph_4[SSD1306_GLYPH_WIDTH] = { 0x18, 0x14, 0x12, 0x7F, 0x10 };
    static const uint8_t glyph_5[SSD1306_GLYPH_WIDTH] = { 0x27, 0x45, 0x45, 0x45, 0x39 };
    static const uint8_t glyph_6[SSD1306_GLYPH_WIDTH] = { 0x3C, 0x4A, 0x49, 0x49, 0x30 };
    static const uint8_t glyph_7[SSD1306_GLYPH_WIDTH] = { 0x01, 0x71, 0x09, 0x05, 0x03 };
    static const uint8_t glyph_8[SSD1306_GLYPH_WIDTH] = { 0x36, 0x49, 0x49, 0x49, 0x36 };
    static const uint8_t glyph_9[SSD1306_GLYPH_WIDTH] = { 0x06, 0x49, 0x49, 0x29, 0x1E };
    static const uint8_t glyph_A[SSD1306_GLYPH_WIDTH] = { 0x7E, 0x11, 0x11, 0x11, 0x7E };
    static const uint8_t glyph_B[SSD1306_GLYPH_WIDTH] = { 0x7F, 0x49, 0x49, 0x49, 0x36 };
    static const uint8_t glyph_C[SSD1306_GLYPH_WIDTH] = { 0x3E, 0x41, 0x41, 0x41, 0x22 };
    static const uint8_t glyph_I[SSD1306_GLYPH_WIDTH] = { 0x00, 0x41, 0x7F, 0x41, 0x00 };
    static const uint8_t glyph_N[SSD1306_GLYPH_WIDTH] = { 0x7F, 0x02, 0x0C, 0x10, 0x7F };
    static const uint8_t glyph_P[SSD1306_GLYPH_WIDTH] = { 0x7F, 0x09, 0x09, 0x09, 0x06 };
    static const uint8_t glyph_R[SSD1306_GLYPH_WIDTH] = { 0x7F, 0x09, 0x19, 0x29, 0x46 };
    static const uint8_t glyph_S[SSD1306_GLYPH_WIDTH] = { 0x26, 0x49, 0x49, 0x49, 0x32 };
    static const uint8_t glyph_T[SSD1306_GLYPH_WIDTH] = { 0x01, 0x01, 0x7F, 0x01, 0x01 };
    static const uint8_t glyph_W[SSD1306_GLYPH_WIDTH] = { 0x7F, 0x20, 0x18, 0x20, 0x7F };
    static const uint8_t glyph_Y[SSD1306_GLYPH_WIDTH] = { 0x03, 0x04, 0x78, 0x04, 0x03 };

    switch (character) {
        case 'A':
            return glyph_A;
        case 'B':
            return glyph_B;
        case 'C':
            return glyph_C;
        case 'I':
            return glyph_I;
        case '-':
            return glyph_minus;
        case 'N':
            return glyph_N;
        case '.':
            return glyph_dot;
        case '0':
            return glyph_0;
        case '1':
            return glyph_1;
        case '2':
            return glyph_2;
        case '3':
            return glyph_3;
        case '4':
            return glyph_4;
        case '5':
            return glyph_5;
        case '6':
            return glyph_6;
        case '7':
            return glyph_7;
        case '8':
            return glyph_8;
        case '9':
            return glyph_9;
        case 'P':
            return glyph_P;
        case 'R':
            return glyph_R;
        case 'S':
            return glyph_S;
        case 'T':
            return glyph_T;
        case 'W':
            return glyph_W;
        case 'Y':
            return glyph_Y;
        case ' ':
        default:
            return glyph_space;
    }
}

static esp_err_t ssd1306_oled_driver_draw_char(uint8_t x, uint8_t page, char character)
{
    const uint8_t *glyph = NULL;
    uint16_t buffer_index = 0U;

    if ((page >= SSD1306_PAGE_COUNT) || (x > (s_oled_config.width - SSD1306_CHAR_WIDTH))) {
        return ESP_ERR_INVALID_ARG;
    }

    glyph = ssd1306_oled_driver_get_glyph(character);
    buffer_index = (uint16_t)(page * s_oled_config.width) + x;

    memcpy(&s_oled_buffer[buffer_index], glyph, SSD1306_GLYPH_WIDTH);
    s_oled_buffer[buffer_index + SSD1306_GLYPH_WIDTH] = 0x00U;
    return ESP_OK;
}

esp_err_t ssd1306_oled_driver_init(const ssd1306_oled_driver_config_t *config)
{
    esp_err_t ret = ESP_OK;
    uint8_t original_address = 0U;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->width != 128U) || (config->height != 64U) || (config->clock_hz == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "ssd1306 oled driver already initialized");
        return ESP_OK;
    }

    s_oled_config = *config;
    original_address = s_oled_config.device_address;
    memset(s_oled_buffer, 0, sizeof(s_oled_buffer));

    ret = ssd1306_oled_driver_ensure_i2c_ready(config);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = ssd1306_oled_driver_run_init_sequence();
    if ((ret != ESP_OK) && (original_address == SSD1306_PRIMARY_I2C_ADDRESS)) {
        ESP_LOGW(TAG, "oled not responding at 0x%02X, trying 0x%02X", original_address, SSD1306_SECONDARY_I2C_ADDRESS);
        s_oled_config.device_address = SSD1306_SECONDARY_I2C_ADDRESS;
        ret = ssd1306_oled_driver_run_init_sequence();
    } else if ((ret != ESP_OK) && (original_address == SSD1306_SECONDARY_I2C_ADDRESS)) {
        ESP_LOGW(TAG, "oled not responding at 0x%02X, trying 0x%02X", original_address, SSD1306_PRIMARY_I2C_ADDRESS);
        s_oled_config.device_address = SSD1306_PRIMARY_I2C_ADDRESS;
        ret = ssd1306_oled_driver_run_init_sequence();
    }

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "ssd1306 init sequence failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(
        TAG,
        "ssd1306 oled initialized on I2C port %d, address 0x%02X",
        (int)config->i2c_port,
        s_oled_config.device_address);
    return ESP_OK;
}

esp_err_t ssd1306_oled_driver_clear(void)
{
    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(s_oled_buffer, 0, sizeof(s_oled_buffer));
    return ESP_OK;
}

esp_err_t ssd1306_oled_driver_draw_string(uint8_t x, uint8_t page, const char *text)
{
    uint8_t cursor_x = x;

    if (text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    while ((*text != '\0') && (cursor_x <= (s_oled_config.width - SSD1306_CHAR_WIDTH))) {
        esp_err_t ret = ssd1306_oled_driver_draw_char(cursor_x, page, *text);
        if (ret != ESP_OK) {
            return ret;
        }

        cursor_x = (uint8_t)(cursor_x + SSD1306_CHAR_WIDTH);
        text++;
    }

    return ESP_OK;
}

esp_err_t ssd1306_oled_driver_refresh(void)
{
    uint8_t page = 0U;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    for (page = 0U; page < SSD1306_PAGE_COUNT; page++) {
        uint16_t offset = (uint16_t)(page * s_oled_config.width);

        ESP_ERROR_CHECK(ssd1306_oled_driver_write_command((uint8_t)(0xB0U + page)));
        ESP_ERROR_CHECK(ssd1306_oled_driver_write_command(0x00));
        ESP_ERROR_CHECK(ssd1306_oled_driver_write_command(0x10));
        ESP_ERROR_CHECK(ssd1306_oled_driver_write_data(&s_oled_buffer[offset], s_oled_config.width));
    }

    return ESP_OK;
}
