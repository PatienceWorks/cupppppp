#include "jy61p_driver.h"

#include <inttypes.h>
#include <string.h>

#include "jy61p_port_esp32.h"

#include "esp_log.h"

/*
 * 这一层把 JY61P 设备动作封装成简单 API。
 * 它不直接调用 ESP-IDF 的 uart_xxx 函数，而是通过 jy61p_port_esp32.c。
 * 这样做的好处是：协议层、设备层、ESP32-S3 平台层职责清楚，调试时更容易定位问题。
 */
#define JY61P_COMMAND_DELAY_MS     20U

static const char *TAG = "jy61p_driver";

/* 驱动只管理一个 JY61P，所以这里用 static 全局状态保存配置和解析器。 */
static jy61p_driver_config_t s_jy61p_driver_config;
static jy61p_protocol_parser_t s_protocol_parser;
static bool s_is_initialized = false;

static esp_err_t jy61p_driver_send_command(const uint8_t *command, size_t command_length)
{
    if ((command == NULL) || (command_length == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    return jy61p_port_esp32_write(command, command_length);
}

static esp_err_t jy61p_driver_write_register(uint8_t register_address, uint16_t register_value)
{
    /* JY61P 写寄存器命令固定 5 字节，具体格式由 protocol 层生成。 */
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH] = { 0 };

    if (jy61p_protocol_build_write_register_command(register_address, register_value, command) == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    return jy61p_driver_send_command(command, sizeof(command));
}

esp_err_t jy61p_driver_init(const jy61p_driver_config_t *config)
{
    jy61p_port_esp32_config_t port_config = { 0 };
    esp_err_t ret = ESP_OK;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->baud_rate == 0U) || (config->rx_buffer_size == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "jy61p driver already initialized");
        return ESP_OK;
    }

    /* 保存配置，后续读写、切波特率都需要知道当前 UART 参数。 */
    s_jy61p_driver_config = *config;
    jy61p_protocol_parser_init(&s_protocol_parser);

    /* driver config 转成 port config；port 层才真正接触 ESP-IDF UART API。 */
    port_config.uart_port = config->uart_port;
    port_config.tx_gpio = config->tx_gpio;
    port_config.rx_gpio = config->rx_gpio;
    port_config.baud_rate = config->baud_rate;
    port_config.rx_buffer_size = config->rx_buffer_size;
    port_config.tx_buffer_size = config->tx_buffer_size;

    ret = jy61p_port_esp32_init(&port_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_port_esp32_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(
        TAG,
        "jy61p driver initialized, uart=%d, tx=%d, rx=%d, baud=%" PRIu32,
        (int)config->uart_port,
        (int)config->tx_gpio,
        (int)config->rx_gpio,
        config->baud_rate);
    return ESP_OK;
}

esp_err_t jy61p_driver_read(jy61p_driver_data_t *data, uint32_t timeout_ms)
{
    uint8_t read_buffer[32] = { 0 };
    int64_t deadline_us = 0;
    bool has_new_frame = false;

    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /*
     * UART 收到的是连续字节流，不一定刚好一次读到完整 11 字节。
     * 所以这里不断读取一小段字节，再逐字节交给协议解析器拼帧。
     */
    deadline_us = jy61p_port_esp32_get_time_us() + ((int64_t)timeout_ms * 1000LL);
    while (jy61p_port_esp32_get_time_us() <= deadline_us) {
        size_t bytes_read = 0U;
        esp_err_t ret = jy61p_port_esp32_read(read_buffer, sizeof(read_buffer), 20U, &bytes_read);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "jy61p_port_esp32_read failed: %s", esp_err_to_name(ret));
            return ret;
        }

        for (size_t index = 0U; index < bytes_read; index++) {
            if (jy61p_protocol_consume_byte(
                    &s_protocol_parser,
                    read_buffer[index],
                    jy61p_port_esp32_get_time_us())) {
                has_new_frame = true;
            }
        }

        if (has_new_frame) {
            const jy61p_protocol_data_t *latest_data = jy61p_protocol_get_latest_data(&s_protocol_parser);

            if (latest_data == NULL) {
                return ESP_FAIL;
            }

            *data = *latest_data;
            /* 本次有效数据已经交给调用者，清掉标志位，等待下一帧新数据。 */
            jy61p_protocol_reset_data_valid(&s_protocol_parser);
            return ESP_OK;
        }
    }

    return ESP_ERR_TIMEOUT;
}

esp_err_t jy61p_driver_set_baud_rate(uint32_t baud_rate)
{
    esp_err_t ret = ESP_OK;

    if (baud_rate == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_jy61p_driver_config.baud_rate == baud_rate) {
        return ESP_OK;
    }

    ret = jy61p_port_esp32_set_baud_rate(baud_rate);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_port_esp32_set_baud_rate failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = jy61p_port_esp32_flush_input();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_port_esp32_flush_input failed after baud switch: %s", esp_err_to_name(ret));
        return ret;
    }

    /* 波特率改变后，旧缓冲区里的字节可能已经不完整，重新初始化解析状态更稳。 */
    s_jy61p_driver_config.baud_rate = baud_rate;
    jy61p_protocol_parser_init(&s_protocol_parser);
    ESP_LOGW(TAG, "JY61P UART baud changed to %" PRIu32, baud_rate);
    return ESP_OK;
}

uint32_t jy61p_driver_get_baud_rate(void)
{
    return s_jy61p_driver_config.baud_rate;
}

esp_err_t jy61p_driver_configure_output_content(uint16_t output_mask)
{
    esp_err_t ret = ESP_OK;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /*
     * JY61P 修改配置的常见顺序：
     * 1. unlock 解锁寄存器写入；
     * 2. 写目标寄存器；
     * 3. save 保存到模块内部。
     * 每步之间留一点延时，给模块固件处理命令。
     */
    ret = jy61p_driver_write_register(JY61P_PROTOCOL_REGISTER_UNLOCK, JY61P_PROTOCOL_UNLOCK_VALUE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "unlock command failed: %s", esp_err_to_name(ret));
        return ret;
    }

    jy61p_port_esp32_delay_ms(JY61P_COMMAND_DELAY_MS);

    ret = jy61p_driver_write_register(JY61P_PROTOCOL_REGISTER_OUTPUT_CONTENT, output_mask);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "set output content failed: %s", esp_err_to_name(ret));
        return ret;
    }

    jy61p_port_esp32_delay_ms(JY61P_COMMAND_DELAY_MS);

    ret = jy61p_driver_write_register(JY61P_PROTOCOL_REGISTER_SAVE, 0x0000U);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "save command failed: %s", esp_err_to_name(ret));
        return ret;
    }

    jy61p_port_esp32_delay_ms(100U);

    ret = jy61p_port_esp32_flush_input();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_port_esp32_flush_input failed after config: %s", esp_err_to_name(ret));
        return ret;
    }

    jy61p_protocol_parser_init(&s_protocol_parser);
    ESP_LOGI(TAG, "configured JY61P output content mask=0x%04X", output_mask);
    return ESP_OK;
}

esp_err_t jy61p_driver_read_register_block(uint8_t start_register, uint16_t values[4], uint32_t timeout_ms)
{
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH] = { 0 };
    uint8_t frame[JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH] = { 0 };
    size_t frame_index = 0U;
    int64_t deadline_us = 0;
    esp_err_t ret = ESP_OK;

    if (values == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 读寄存器前先清输入缓冲，避免把之前的数据帧误当作寄存器响应。 */
    ret = jy61p_port_esp32_flush_input();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_port_esp32_flush_input failed: %s", esp_err_to_name(ret));
        return ret;
    }

    if (jy61p_protocol_build_read_register_command(start_register, command) == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    ret = jy61p_driver_send_command(command, sizeof(command));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "read register command failed: %s", esp_err_to_name(ret));
        return ret;
    }

    deadline_us = jy61p_port_esp32_get_time_us() + ((int64_t)timeout_ms * 1000LL);
    while (jy61p_port_esp32_get_time_us() <= deadline_us) {
        uint8_t byte = 0U;
        size_t bytes_read = 0U;

        ret = jy61p_port_esp32_read(&byte, 1U, 20U, &bytes_read);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "jy61p_port_esp32_read failed during register read: %s", esp_err_to_name(ret));
            return ret;
        }

        if (bytes_read == 0U) {
            continue;
        }

        /* 寄存器响应也是字节流，这里手动找 0x55 头和 0x71 响应类型。 */
        if (frame_index == 0U) {
            if (byte == JY61P_PROTOCOL_FRAME_HEADER) {
                frame[frame_index++] = byte;
            }
            continue;
        }

        if ((frame_index == 1U) && (byte != JY61P_PROTOCOL_TYPE_READ_REGISTER)) {
            if (byte == JY61P_PROTOCOL_FRAME_HEADER) {
                frame[0] = JY61P_PROTOCOL_FRAME_HEADER;
                frame_index = 1U;
            } else {
                frame_index = 0U;
            }
            continue;
        }

        frame[frame_index++] = byte;
        if (frame_index < JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH) {
            continue;
        }

        frame_index = 0U;
        if (!jy61p_protocol_parse_register_response(frame, start_register, values)) {
            continue;
        }

        ret = jy61p_port_esp32_flush_input();
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "jy61p_port_esp32_flush_input failed: %s", esp_err_to_name(ret));
            return ret;
        }

        jy61p_protocol_parser_init(&s_protocol_parser);
        return ESP_OK;
    }

    return ESP_ERR_TIMEOUT;
}
