#include "servo_driver.h"

#include <inttypes.h>
#include <stdbool.h>

#include "driver/mcpwm_prelude.h"
#include "esp_log.h"

/*
 * 旧版直连舵机实现。
 * 当前新硬件使用 PCA9685A，所以这个文件不应该再占用新板 GPIO；
 * 它保留给学习 ESP32-S3 MCPWM 或临时直连调试使用。
 */
static const char *TAG = "servo_driver";

static servo_driver_config_t s_servo_config;
static bool s_is_initialized = false;
static mcpwm_timer_handle_t s_timer = NULL;
static mcpwm_oper_handle_t s_operator = NULL;
static mcpwm_gen_handle_t s_generator = NULL;
static mcpwm_cmpr_handle_t s_comparator = NULL;

static uint32_t servo_driver_angle_to_pulse_us(uint32_t angle_deg)
{
    /* 舵机常见控制方式：20ms 周期内，高电平 1ms~2ms 对应 0~180 度。 */
    if (angle_deg > s_servo_config.max_angle_deg) {
        angle_deg = s_servo_config.max_angle_deg;
    }

    return s_servo_config.min_pulse_us +
           ((s_servo_config.max_pulse_us - s_servo_config.min_pulse_us) * angle_deg) /
               s_servo_config.max_angle_deg;
}

esp_err_t servo_driver_init(const servo_driver_config_t *config)
{
    mcpwm_timer_config_t timer_config = { 0 };
    mcpwm_operator_config_t operator_config = { 0 };
    mcpwm_comparator_config_t comparator_config = { 0 };
    mcpwm_generator_config_t generator_config = { 0 };
    esp_err_t ret = ESP_OK;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->max_angle_deg == 0U) ||
        (config->min_pulse_us >= config->max_pulse_us) ||
        (config->period_us == 0U) ||
        (config->timebase_resolution_hz == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "servo driver already initialized");
        return ESP_OK;
    }

    s_servo_config = *config;

    /*
     * MCPWM 的基本组合：
     * timer 负责产生周期；
     * operator 把 timer 和输出逻辑连接起来；
     * comparator 决定高电平持续多久；
     * generator 绑定实际 GPIO 并产生波形。
     */
    timer_config.group_id = 0;
    timer_config.clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT;
    timer_config.resolution_hz = s_servo_config.timebase_resolution_hz;
    timer_config.period_ticks = s_servo_config.period_us;
    timer_config.count_mode = MCPWM_TIMER_COUNT_MODE_UP;

    ret = mcpwm_new_timer(&timer_config, &s_timer);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_new_timer failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    operator_config.group_id = 0;
    ret = mcpwm_new_operator(&operator_config, &s_operator);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_new_operator failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    ret = mcpwm_operator_connect_timer(s_operator, s_timer);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_operator_connect_timer failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    comparator_config.flags.update_cmp_on_tez = true;
    ret = mcpwm_new_comparator(s_operator, &comparator_config, &s_comparator);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_new_comparator failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    generator_config.gen_gpio_num = s_servo_config.signal_gpio;
    ret = mcpwm_new_generator(s_operator, &generator_config, &s_generator);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_new_generator failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    /* 计数周期开始时把输出拉高。 */
    ret = mcpwm_generator_set_action_on_timer_event(
        s_generator,
        MCPWM_GEN_TIMER_EVENT_ACTION(
            MCPWM_TIMER_DIRECTION_UP,
            MCPWM_TIMER_EVENT_EMPTY,
            MCPWM_GEN_ACTION_HIGH));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "set timer event action failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    /* 计数到 comparator 值时把输出拉低，高电平宽度就等于 pulse_us。 */
    ret = mcpwm_generator_set_action_on_compare_event(
        s_generator,
        MCPWM_GEN_COMPARE_EVENT_ACTION(
            MCPWM_TIMER_DIRECTION_UP,
            s_comparator,
            MCPWM_GEN_ACTION_LOW));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "set compare event action failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    ret = mcpwm_comparator_set_compare_value(s_comparator, s_servo_config.min_pulse_us);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "set initial compare value failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    ret = mcpwm_timer_enable(s_timer);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_timer_enable failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    ret = mcpwm_timer_start_stop(s_timer, MCPWM_TIMER_START_NO_STOP);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "mcpwm_timer_start_stop failed: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    s_is_initialized = true;
    ESP_LOGI(TAG, "servo driver initialized on GPIO %" PRIi32, (int32_t)s_servo_config.signal_gpio);
    return ESP_OK;

cleanup:
    /* 初始化中途失败时，把已经创建的 MCPWM 资源释放掉。 */
    if (s_generator != NULL) {
        mcpwm_del_generator(s_generator);
        s_generator = NULL;
    }

    if (s_comparator != NULL) {
        mcpwm_del_comparator(s_comparator);
        s_comparator = NULL;
    }

    if (s_operator != NULL) {
        mcpwm_del_operator(s_operator);
        s_operator = NULL;
    }

    if (s_timer != NULL) {
        mcpwm_del_timer(s_timer);
        s_timer = NULL;
    }

    return ret;
}

esp_err_t servo_driver_set_angle(uint32_t angle_deg)
{
    uint32_t pulse_us = 0;
    esp_err_t ret = ESP_OK;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /* set_angle 的本质只是把角度换成脉宽，再更新 comparator。 */
    pulse_us = servo_driver_angle_to_pulse_us(angle_deg);
    ret = mcpwm_comparator_set_compare_value(s_comparator, pulse_us);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "set compare value failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "servo angle=%" PRIu32 " pulse=%" PRIu32 "us", angle_deg, pulse_us);
    return ESP_OK;
}
