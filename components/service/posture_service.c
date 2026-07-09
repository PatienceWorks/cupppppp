#include "posture_service.h"

#include <inttypes.h>
#include <string.h>

#include "board_config.h"
#include "jy61p_driver.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POSTURE_SERVICE_TASK_NAME             "posture_task"
#define POSTURE_SERVICE_TASK_STACK_SIZE       4096U
#define POSTURE_SERVICE_TASK_PRIORITY         5U
#define POSTURE_SERVICE_READ_TIMEOUT_MS       200U
#define POSTURE_SERVICE_LOG_INTERVAL_MS       500U
#define POSTURE_SERVICE_TIMEOUT_LOG_MS        1000U
#define POSTURE_SERVICE_BAUD_SWITCH_MS        1500U
#define POSTURE_SERVICE_OUTPUT_CONFIG_MS      2000U
#define POSTURE_SERVICE_OUTPUT_MASK           0x001EU
#define POSTURE_SERVICE_ANGLE_STALE_US        1000000LL

static const char *TAG = "posture_service";

/*
 * 这里把 JY61P 的串口参数组装成驱动配置。
 * service 层不直接写 GPIO 编号，而是从 board_config.h 读取板级配置。
 */
static const jy61p_driver_config_t s_jy61p_driver_config = {
    .uart_port = BOARD_JY61P_UART_PORT,
    .tx_gpio = BOARD_JY61P_UART_TX_GPIO,
    .rx_gpio = BOARD_JY61P_UART_RX_GPIO,
    .baud_rate = BOARD_JY61P_UART_BAUD_RATE,
    .rx_buffer_size = BOARD_JY61P_UART_RX_BUFFER_SIZE,
    .tx_buffer_size = BOARD_JY61P_UART_TX_BUFFER_SIZE,
};

static const uint32_t s_jy61p_baud_candidates[] = {
    BOARD_JY61P_UART_BAUD_RATE,
    9600U,
    57600U,
    38400U,
    19200U,
    4800U,
};

/*
 * s_latest_posture_data 是给其他模块读取的“最新姿态缓存”。
 * 因为后台任务会写它，其他任务可能同时读它，所以用 portMUX_TYPE 做临界区保护。
 */
static posture_service_data_t s_latest_posture_data;
static portMUX_TYPE s_posture_data_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_is_initialized = false;
static bool s_is_started = false;
static bool s_baud_is_locked = false;
static size_t s_current_baud_candidate_index = 0U;
static TickType_t s_last_output_config_tick = 0;
static bool s_has_logged_register_snapshot = false;
static bool s_register_snapshot_diagnostics_enabled = true;
static bool s_zero_reference_captured = false;
static float s_zero_roll_deg = 0.0f;
static float s_zero_pitch_deg = 0.0f;
static float s_zero_yaw_deg = 0.0f;

static bool posture_service_is_driver_angle_fresh(const jy61p_driver_data_t *data)
{
    /* 传感器数据会带时间戳；太久没更新的角度不应该继续当作当前姿态。 */
    if ((data == NULL) || !data->has_angle_data || (data->angle_timestamp_us <= 0) || (data->timestamp_us <= 0)) {
        return false;
    }

    return (esp_timer_get_time() - data->angle_timestamp_us) <= POSTURE_SERVICE_ANGLE_STALE_US;
}

static float posture_service_normalize_angle_deg(float angle_deg)
{
    while (angle_deg > 180.0f) {
        angle_deg -= 360.0f;
    }

    while (angle_deg <= -180.0f) {
        angle_deg += 360.0f;
    }

    return angle_deg;
}

static void posture_service_capture_zero_reference(const jy61p_driver_data_t *data)
{
    /*
     * 上电后第一次拿到有效角度时，把它当作零点。
     * 后续显示/控制用相对角度，用户摆放设备时就不需要绝对水平。
     */
    if ((data == NULL) || !posture_service_is_driver_angle_fresh(data) || s_zero_reference_captured) {
        return;
    }

    s_zero_roll_deg = data->roll_deg;
    s_zero_pitch_deg = data->pitch_deg;
    s_zero_yaw_deg = data->yaw_deg;
    s_zero_reference_captured = true;

    ESP_LOGI(
        TAG,
        "captured startup zero reference: roll=%.2f pitch=%.2f yaw=%.2f",
        s_zero_roll_deg,
        s_zero_pitch_deg,
        s_zero_yaw_deg);
}

static void posture_service_apply_zero_reference(jy61p_driver_data_t *data)
{
    if ((data == NULL) || !data->has_angle_data || !s_zero_reference_captured) {
        return;
    }

    data->roll_deg = posture_service_normalize_angle_deg(data->roll_deg - s_zero_roll_deg);
    data->pitch_deg = posture_service_normalize_angle_deg(data->pitch_deg - s_zero_pitch_deg);
    data->yaw_deg = posture_service_normalize_angle_deg(data->yaw_deg - s_zero_yaw_deg);
}

static void posture_service_invalidate_cached_data(void)
{
    taskENTER_CRITICAL(&s_posture_data_lock);
    memset(&s_latest_posture_data, 0, sizeof(s_latest_posture_data));
    taskEXIT_CRITICAL(&s_posture_data_lock);
}

static size_t posture_service_find_initial_baud_index(void)
{
    size_t index = 0U;

    for (index = 0U; index < (sizeof(s_jy61p_baud_candidates) / sizeof(s_jy61p_baud_candidates[0])); index++) {
        if (s_jy61p_baud_candidates[index] == BOARD_JY61P_UART_BAUD_RATE) {
            return index;
        }
    }

    return 0U;
}

static void posture_service_try_next_baud(void)
{
    size_t baud_candidate_count = sizeof(s_jy61p_baud_candidates) / sizeof(s_jy61p_baud_candidates[0]);
    uint32_t next_baud_rate = 0U;
    esp_err_t ret = ESP_OK;

    /*
     * 有些 JY61P 模块出厂波特率不同。这里循环尝试常见波特率，
     * 一旦收到合法数据帧，就在主循环里把 s_baud_is_locked 置为 true。
     */
    s_current_baud_candidate_index = (s_current_baud_candidate_index + 1U) % baud_candidate_count;
    next_baud_rate = s_jy61p_baud_candidates[s_current_baud_candidate_index];

    ret = jy61p_driver_set_baud_rate(next_baud_rate);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_driver_set_baud_rate failed: %s", esp_err_to_name(ret));
        return;
    }

    posture_service_invalidate_cached_data();
    ESP_LOGW(TAG, "switching JY61P baud probe to %" PRIu32, next_baud_rate);
    s_last_output_config_tick = 0;
    s_has_logged_register_snapshot = !s_register_snapshot_diagnostics_enabled;
}

static void posture_service_log_register_snapshot(void)
{
    uint16_t values[4] = { 0 };

    if (!s_register_snapshot_diagnostics_enabled) {
        return;
    }

    esp_err_t ret = jy61p_driver_read_register_block(0x02U, values, 300U);
    if (ret != ESP_OK) {
        ESP_LOGW(
            TAG,
            "read register block failed: %s, disabling register snapshot diagnostics",
            esp_err_to_name(ret));
        s_register_snapshot_diagnostics_enabled = false;
        s_has_logged_register_snapshot = true;
        return;
    }

    ESP_LOGI(
        TAG,
        "JY61P registers: RSW=0x%04X RRATE=0x%04X BAUD=0x%04X AXOFFSET=0x%04X",
        values[0],
        values[1],
        values[2],
        values[3]);
    s_has_logged_register_snapshot = true;
}

static void posture_service_task(void *pv_parameters)
{
    TickType_t last_log_tick = 0;
    TickType_t last_timeout_log_tick = 0;
    TickType_t last_baud_switch_tick = xTaskGetTickCount();

    (void)pv_parameters;

    while (1) {
        jy61p_driver_data_t driver_data = { 0 };

        /*
         * 这是姿态服务的后台循环：阻塞等待一帧 JY61P 数据。
         * timeout 不是错误，它只是表示这段时间没有新数据。
         */
        esp_err_t ret = jy61p_driver_read(&driver_data, POSTURE_SERVICE_READ_TIMEOUT_MS);
        if (ret == ESP_ERR_TIMEOUT) {
            if ((xTaskGetTickCount() - last_timeout_log_tick) >=
                pdMS_TO_TICKS(POSTURE_SERVICE_TIMEOUT_LOG_MS)) {
                last_timeout_log_tick = xTaskGetTickCount();
                ESP_LOGW(
                    TAG,
                    "waiting for JY61P data, current baud=%" PRIu32,
                    jy61p_driver_get_baud_rate());
            }

            if ((!s_baud_is_locked) &&
                ((xTaskGetTickCount() - last_baud_switch_tick) >=
                 pdMS_TO_TICKS(POSTURE_SERVICE_BAUD_SWITCH_MS))) {
                last_baud_switch_tick = xTaskGetTickCount();
                posture_service_try_next_baud();
            }
            continue;
        }

        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "jy61p_driver_read failed: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(POSTURE_SERVICE_READ_TIMEOUT_MS));
            continue;
        }

        if (!s_baud_is_locked) {
            s_baud_is_locked = true;
            ESP_LOGI(TAG, "JY61P baud locked at %" PRIu32, jy61p_driver_get_baud_rate());
            posture_service_log_register_snapshot();
        } else if (!s_has_logged_register_snapshot) {
            posture_service_log_register_snapshot();
        }

        if (driver_data.has_angle_data) {
            s_has_logged_register_snapshot = true;
        }

        last_baud_switch_tick = xTaskGetTickCount();

        posture_service_capture_zero_reference(&driver_data);
        posture_service_apply_zero_reference(&driver_data);

        if ((!posture_service_is_driver_angle_fresh(&driver_data)) &&
            ((s_last_output_config_tick == 0) ||
             ((xTaskGetTickCount() - s_last_output_config_tick) >=
              pdMS_TO_TICKS(POSTURE_SERVICE_OUTPUT_CONFIG_MS)))) {
            s_last_output_config_tick = xTaskGetTickCount();
            ESP_LOGW(TAG, "JY61P angle data stale or missing, sending output-content config");
            ret = jy61p_driver_configure_output_content(POSTURE_SERVICE_OUTPUT_MASK);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "jy61p_driver_configure_output_content failed: %s", esp_err_to_name(ret));
            } else {
                posture_service_invalidate_cached_data();
                s_has_logged_register_snapshot = !s_register_snapshot_diagnostics_enabled;
            }
            continue;
        }

        /* 更新共享缓存时进入临界区，避免其他任务读到一半新一半旧的数据。 */
        taskENTER_CRITICAL(&s_posture_data_lock);
        s_latest_posture_data.accel_x_g = driver_data.accel_x_g;
        s_latest_posture_data.accel_y_g = driver_data.accel_y_g;
        s_latest_posture_data.accel_z_g = driver_data.accel_z_g;
        s_latest_posture_data.has_accel_data = driver_data.has_accel_data;
        s_latest_posture_data.accel_timestamp_us = driver_data.accel_timestamp_us;
        s_latest_posture_data.gyro_x_dps = driver_data.gyro_x_dps;
        s_latest_posture_data.gyro_y_dps = driver_data.gyro_y_dps;
        s_latest_posture_data.gyro_z_dps = driver_data.gyro_z_dps;
        s_latest_posture_data.has_gyro_data = driver_data.has_gyro_data;
        s_latest_posture_data.gyro_timestamp_us = driver_data.gyro_timestamp_us;
        s_latest_posture_data.roll_deg = driver_data.roll_deg;
        s_latest_posture_data.pitch_deg = driver_data.pitch_deg;
        s_latest_posture_data.yaw_deg = driver_data.yaw_deg;
        s_latest_posture_data.has_angle_data = driver_data.has_angle_data;
        s_latest_posture_data.angle_timestamp_us = driver_data.angle_timestamp_us;
        s_latest_posture_data.temperature_c = driver_data.temperature_c;
        s_latest_posture_data.timestamp_us = driver_data.timestamp_us;
        s_latest_posture_data.is_data_valid = driver_data.is_data_valid;
        s_latest_posture_data.last_frame_type = driver_data.last_frame_type;
        taskEXIT_CRITICAL(&s_posture_data_lock);

        if ((xTaskGetTickCount() - last_log_tick) >= pdMS_TO_TICKS(POSTURE_SERVICE_LOG_INTERVAL_MS)) {
            last_log_tick = xTaskGetTickCount();
            if (posture_service_is_driver_angle_fresh(&driver_data)) {
                ESP_LOGI(
                    TAG,
                    "roll=%.2f pitch=%.2f yaw=%.2f accel=(%.2f, %.2f, %.2f) gyro=(%.2f, %.2f, %.2f)",
                    driver_data.roll_deg,
                    driver_data.pitch_deg,
                    driver_data.yaw_deg,
                    driver_data.accel_x_g,
                    driver_data.accel_y_g,
                    driver_data.accel_z_g,
                    driver_data.gyro_x_dps,
                    driver_data.gyro_y_dps,
                    driver_data.gyro_z_dps);
            } else {
                ESP_LOGI(
                    TAG,
                    "received JY61P frame type=0x%02X, angle data stale or missing",
                    driver_data.last_frame_type);
            }
        }
    }
}

esp_err_t posture_service_init(void)
{
    esp_err_t ret = ESP_OK;

    if (s_is_initialized) {
        ESP_LOGW(TAG, "posture service already initialized");
        return ESP_OK;
    }

    memset(&s_latest_posture_data, 0, sizeof(s_latest_posture_data));
    s_baud_is_locked = false;
    s_current_baud_candidate_index = posture_service_find_initial_baud_index();
    s_last_output_config_tick = 0;
    s_has_logged_register_snapshot = false;
    s_register_snapshot_diagnostics_enabled = true;
    s_zero_reference_captured = false;
    s_zero_roll_deg = 0.0f;
    s_zero_pitch_deg = 0.0f;
    s_zero_yaw_deg = 0.0f;

    /* init 阶段只做驱动初始化，不创建循环任务。 */
    ret = jy61p_driver_init(&s_jy61p_driver_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "jy61p_driver_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(
        TAG,
        "posture service initialized, starting baud probe at %" PRIu32,
        jy61p_driver_get_baud_rate());
    return ESP_OK;
}

esp_err_t posture_service_start(void)
{
    BaseType_t task_created = pdFALSE;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_is_started) {
        ESP_LOGW(TAG, "posture service already started");
        return ESP_OK;
    }

    /*
     * xTaskCreate 是 FreeRTOS 创建任务的 API。
     * 从这里开始，posture_service_task() 会在后台独立循环运行。
     */
    task_created = xTaskCreate(
        posture_service_task,
        POSTURE_SERVICE_TASK_NAME,
        POSTURE_SERVICE_TASK_STACK_SIZE,
        NULL,
        POSTURE_SERVICE_TASK_PRIORITY,
        NULL);
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate failed");
        return ESP_FAIL;
    }

    s_is_started = true;
    ESP_LOGI(TAG, "posture service started");
    return ESP_OK;
}

esp_err_t posture_service_get_data(posture_service_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 读取共享缓存也要进入临界区，和写入端成对保护。 */
    taskENTER_CRITICAL(&s_posture_data_lock);
    *data = s_latest_posture_data;
    taskEXIT_CRITICAL(&s_posture_data_lock);

    if (!data->is_data_valid) {
        return ESP_ERR_INVALID_STATE;
    }

    return ESP_OK;
}
