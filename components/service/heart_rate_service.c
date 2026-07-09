#include "heart_rate_service.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

#include "board_config.h"
#include "max30102_driver.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define HEART_RATE_TASK_NAME                "heart_rate_task"
#define HEART_RATE_TASK_STACK_SIZE          4096U
#define HEART_RATE_TASK_PRIORITY            5U
#define HEART_RATE_POLL_INTERVAL_MS         20U
#define HEART_RATE_MAX_SAMPLES_PER_READ     8U
#define HEART_RATE_FINGER_IR_THRESHOLD      10000U
#define HEART_RATE_FINGER_ENTER_DELTA       1800U
#define HEART_RATE_FINGER_EXIT_DELTA        700U
#define HEART_RATE_FINGER_EXIT_SPAN         60U
#define HEART_RATE_FINGER_ENTER_SAMPLES     3U
#define HEART_RATE_FINGER_RELEASE_SAMPLES   10U
#define HEART_RATE_IR_WINDOW_SIZE           25U
#define HEART_RATE_AMBIENT_IR_DELTA         600U
#define HEART_RATE_MIN_WAVEFORM_SPAN        20U
#define HEART_RATE_READY_WAVEFORM_SPAN      120U
#define HEART_RATE_GOOD_WAVEFORM_SPAN       450U
#define HEART_RATE_GOOD_IR_DELTA            9000U
#define HEART_RATE_DC_ALPHA                 0.05f
#define HEART_RATE_FILTER_ALPHA             0.35f
#define HEART_RATE_AMPLITUDE_ALPHA          0.05f
#define HEART_RATE_MIN_PEAK_THRESHOLD       45.0f
#define HEART_RATE_MIN_INTERVAL_US          375000LL
#define HEART_RATE_MAX_INTERVAL_US          2000000LL
#define HEART_RATE_STALE_BEAT_TIMEOUT_US    3000000LL
#define HEART_RATE_MIN_VALID_BPM            35.0f
#define HEART_RATE_MAX_VALID_BPM            180.0f
#define HEART_RATE_AVERAGE_WINDOW           5U
#define HEART_RATE_MIN_STABLE_BEATS         3U
#define HEART_RATE_STABLE_BPM_JUMP_MAX      16.0f
#define HEART_RATE_STABLE_BPM_OUTLIER_MAX   24.0f
#define HEART_RATE_READY_HOLD_US            3000000LL
#define HEART_RATE_READY_CONFIDENCE         65U
#define HEART_RATE_READY_HOLD_CONFIDENCE    55U
#define HEART_RATE_LOG_INTERVAL_MS          1000U

static const char *TAG = "heart_rate_service";

/* MAX30102 的 I2C 参数来自 board_config.h，便于后续换引脚时只改板级配置。 */
static const max30102_driver_config_t s_max30102_driver_config = {
    .i2c_port = BOARD_MAX30102_I2C_PORT,
    .scl_gpio = BOARD_MAX30102_I2C_SCL_GPIO,
    .sda_gpio = BOARD_MAX30102_I2C_SDA_GPIO,
    .int_gpio = BOARD_MAX30102_INT_GPIO,
    .clock_hz = BOARD_MAX30102_I2C_CLOCK_HZ,
    .device_address = BOARD_MAX30102_I2C_ADDRESS,
};

/*
 * 心率算法在后台任务中运行，显示服务会读取最新结果。
 * 因此这里也用临界区保护共享缓存。
 */
static heart_rate_service_data_t s_latest_heart_rate_data;
static portMUX_TYPE s_heart_rate_data_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_is_initialized = false;
static bool s_is_started = false;

static bool s_filter_initialized = false;
static float s_dc_estimate = 0.0f;
static float s_filtered_signal = 0.0f;
static float s_previous_filtered_signal = 0.0f;
static float s_previous_signal_1 = 0.0f;
static float s_previous_signal_2 = 0.0f;
static int64_t s_previous_signal_1_timestamp_us = 0;
static int64_t s_previous_signal_2_timestamp_us = 0;
static float s_signal_amplitude = 0.0f;
static int64_t s_last_beat_timestamp_us = 0;
static float s_bpm_history[HEART_RATE_AVERAGE_WINDOW] = { 0 };
static size_t s_bpm_history_count = 0U;
static size_t s_bpm_history_index = 0U;
static uint32_t s_low_signal_sample_count = 0U;
static uint32_t s_high_signal_sample_count = 0U;
static uint32_t s_recent_ir_values[HEART_RATE_IR_WINDOW_SIZE] = { 0 };
static size_t s_recent_ir_count = 0U;
static size_t s_recent_ir_index = 0U;
static uint32_t s_ambient_ir_baseline = 0U;
static bool s_ambient_ir_baseline_valid = false;
static float s_last_valid_bpm = 0.0f;
static uint8_t s_stable_beat_count = 0U;
static float s_stable_bpm = 0.0f;
static int64_t s_last_ready_timestamp_us = 0;

static void heart_rate_service_reset_detection_state(void)
{
    /* 手指移开、信号中断或重新开始测量时，要清空滤波和峰值检测状态。 */
    s_filter_initialized = false;
    s_dc_estimate = 0.0f;
    s_filtered_signal = 0.0f;
    s_previous_filtered_signal = 0.0f;
    s_previous_signal_1 = 0.0f;
    s_previous_signal_2 = 0.0f;
    s_previous_signal_1_timestamp_us = 0;
    s_previous_signal_2_timestamp_us = 0;
    s_signal_amplitude = 0.0f;
    s_last_beat_timestamp_us = 0;
    s_bpm_history_count = 0U;
    s_bpm_history_index = 0U;
    memset(s_bpm_history, 0, sizeof(s_bpm_history));
    s_recent_ir_count = 0U;
    s_recent_ir_index = 0U;
    memset(s_recent_ir_values, 0, sizeof(s_recent_ir_values));
    s_last_valid_bpm = 0.0f;
    s_stable_beat_count = 0U;
    s_stable_bpm = 0.0f;
    s_last_ready_timestamp_us = 0;
}

static void heart_rate_service_update_average_bpm(float bpm, heart_rate_service_data_t *data)
{
    float sorted_bpm[HEART_RATE_AVERAGE_WINDOW] = { 0 };
    float average_sum = 0.0f;
    size_t average_start = 0U;
    size_t average_end = 0U;
    size_t index = 0U;
    size_t sort_index = 0U;

    if (data == NULL) {
        return;
    }

    /*
     * 使用一个小窗口保存最近几次 BPM，并在窗口满时去掉最高/最低值再平均。
     * 这能减少单次误检峰值带来的显示跳动。
     */
    s_bpm_history[s_bpm_history_index] = bpm;
    s_bpm_history_index = (s_bpm_history_index + 1U) % HEART_RATE_AVERAGE_WINDOW;
    if (s_bpm_history_count < HEART_RATE_AVERAGE_WINDOW) {
        s_bpm_history_count++;
    }

    for (index = 0U; index < s_bpm_history_count; index++) {
        sorted_bpm[index] = s_bpm_history[index];
    }

    for (index = 1U; index < s_bpm_history_count; index++) {
        float value = sorted_bpm[index];
        sort_index = index;
        while ((sort_index > 0U) && (sorted_bpm[sort_index - 1U] > value)) {
            sorted_bpm[sort_index] = sorted_bpm[sort_index - 1U];
            sort_index--;
        }
        sorted_bpm[sort_index] = value;
    }

    average_end = s_bpm_history_count;
    if (s_bpm_history_count >= HEART_RATE_AVERAGE_WINDOW) {
        average_start = 1U;
        average_end = HEART_RATE_AVERAGE_WINDOW - 1U;
    }

    for (index = average_start; index < average_end; index++) {
        average_sum += sorted_bpm[index];
    }

    data->average_bpm = average_sum / (float)(average_end - average_start);
}

static heart_rate_signal_quality_t heart_rate_service_evaluate_signal_quality(uint32_t ir_span, uint32_t ir_delta)
{
    /* 信号质量主要看波形是否有足够起伏，以及是否明显高于环境光基线。 */
    if ((ir_span < HEART_RATE_MIN_WAVEFORM_SPAN) || (ir_delta < HEART_RATE_AMBIENT_IR_DELTA)) {
        return HEART_RATE_SIGNAL_QUALITY_NONE;
    }

    if ((ir_span >= HEART_RATE_GOOD_WAVEFORM_SPAN) && (ir_delta >= HEART_RATE_GOOD_IR_DELTA)) {
        return HEART_RATE_SIGNAL_QUALITY_GOOD;
    }

    if (ir_span >= HEART_RATE_READY_WAVEFORM_SPAN) {
        return HEART_RATE_SIGNAL_QUALITY_FAIR;
    }

    return HEART_RATE_SIGNAL_QUALITY_WEAK;
}

static uint8_t heart_rate_service_calculate_confidence_percent(
    uint32_t ir_span,
    uint32_t ir_delta,
    uint8_t stable_beat_count,
    bool has_heart_rate)
{
    uint32_t span_score = 0U;
    uint32_t delta_score = 0U;
    uint32_t beat_score = 0U;
    uint32_t total_score = 0U;

    if (!has_heart_rate) {
        return 0U;
    }

    span_score = (ir_span * 40U) / HEART_RATE_GOOD_WAVEFORM_SPAN;
    if (span_score > 40U) {
        span_score = 40U;
    }

    delta_score = (ir_delta * 30U) / HEART_RATE_GOOD_IR_DELTA;
    if (delta_score > 30U) {
        delta_score = 30U;
    }

    beat_score = (stable_beat_count * 30U) / HEART_RATE_MIN_STABLE_BEATS;
    if (beat_score > 30U) {
        beat_score = 30U;
    }

    total_score = span_score + delta_score + beat_score;
    if (total_score > 100U) {
        total_score = 100U;
    }

    return (uint8_t)total_score;
}

static bool heart_rate_service_is_measurement_ready(
    bool finger_present,
    bool has_heart_rate,
    uint8_t stable_beat_count,
    heart_rate_signal_quality_t signal_quality,
    uint8_t confidence_percent)
{
    return finger_present &&
        has_heart_rate &&
        (s_stable_bpm > 0.0f) &&
        (stable_beat_count >= HEART_RATE_MIN_STABLE_BEATS) &&
        (signal_quality >= HEART_RATE_SIGNAL_QUALITY_FAIR) &&
        (confidence_percent >= HEART_RATE_READY_CONFIDENCE);
}

static bool heart_rate_service_can_hold_ready_state(const heart_rate_service_data_t *data)
{
    if ((data == NULL) ||
        !data->finger_present ||
        !data->has_heart_rate ||
        (s_stable_bpm <= 0.0f) ||
        (s_last_ready_timestamp_us <= 0) ||
        (data->sample_timestamp_us <= 0) ||
        (data->stable_beat_count < HEART_RATE_MIN_STABLE_BEATS) ||
        (data->confidence_percent < HEART_RATE_READY_HOLD_CONFIDENCE) ||
        (data->signal_quality < HEART_RATE_SIGNAL_QUALITY_FAIR)) {
        return false;
    }

    return (data->sample_timestamp_us - s_last_ready_timestamp_us) <= HEART_RATE_READY_HOLD_US;
}

static const char *heart_rate_service_signal_quality_to_string(heart_rate_signal_quality_t quality)
{
    switch (quality) {
        case HEART_RATE_SIGNAL_QUALITY_WEAK:
            return "weak";
        case HEART_RATE_SIGNAL_QUALITY_FAIR:
            return "fair";
        case HEART_RATE_SIGNAL_QUALITY_GOOD:
            return "good";
        case HEART_RATE_SIGNAL_QUALITY_NONE:
        default:
            return "none";
    }
}

static void heart_rate_service_store_data(const heart_rate_service_data_t *data)
{
    if (data == NULL) {
        return;
    }

    taskENTER_CRITICAL(&s_heart_rate_data_lock);
    s_latest_heart_rate_data = *data;
    taskEXIT_CRITICAL(&s_heart_rate_data_lock);
}

static void heart_rate_service_push_ir_value(uint32_t ir_value)
{
    s_recent_ir_values[s_recent_ir_index] = ir_value;
    s_recent_ir_index = (s_recent_ir_index + 1U) % HEART_RATE_IR_WINDOW_SIZE;
    if (s_recent_ir_count < HEART_RATE_IR_WINDOW_SIZE) {
        s_recent_ir_count++;
    }
}

static uint32_t heart_rate_service_get_recent_ir_span(void)
{
    uint32_t min_value = UINT32_MAX;
    uint32_t max_value = 0U;
    size_t index = 0U;

    if (s_recent_ir_count == 0U) {
        return 0U;
    }

    for (index = 0U; index < s_recent_ir_count; index++) {
        uint32_t value = s_recent_ir_values[index];
        if (value < min_value) {
            min_value = value;
        }
        if (value > max_value) {
            max_value = value;
        }
    }

    return max_value - min_value;
}

static uint32_t heart_rate_service_get_ir_delta_from_ambient(uint32_t ir_value)
{
    if (!s_ambient_ir_baseline_valid) {
        return 0U;
    }

    if (ir_value >= s_ambient_ir_baseline) {
        return ir_value - s_ambient_ir_baseline;
    }

    return s_ambient_ir_baseline - ir_value;
}

static void heart_rate_service_update_ambient_baseline(uint32_t ir_value, uint32_t ir_span)
{
    if ((ir_span >= HEART_RATE_MIN_WAVEFORM_SPAN) || (ir_value < HEART_RATE_FINGER_IR_THRESHOLD)) {
        return;
    }

    if (!s_ambient_ir_baseline_valid) {
        s_ambient_ir_baseline = ir_value;
        s_ambient_ir_baseline_valid = true;
        return;
    }

    s_ambient_ir_baseline = (uint32_t)(((uint64_t)s_ambient_ir_baseline * 15U + ir_value) / 16U);
}

static void heart_rate_service_handle_finger_removed(const max30102_driver_sample_t *sample)
{
    heart_rate_service_data_t data = { 0 };

    if (sample == NULL) {
        return;
    }

    data.red_value = sample->red_value;
    data.ir_value = sample->ir_value;
    data.sample_timestamp_us = sample->timestamp_us;
    data.finger_present = false;
    data.has_heart_rate = false;
    data.is_data_valid = true;

    heart_rate_service_reset_detection_state();
    heart_rate_service_store_data(&data);
}

static void heart_rate_service_process_sample(const max30102_driver_sample_t *sample)
{
    heart_rate_service_data_t data = { 0 };
    float ac_component = 0.0f;
    float threshold = 0.0f;
    uint32_t ir_span = 0U;
    uint32_t ir_delta = 0U;
    bool finger_candidate = false;
    bool finger_is_locked = s_latest_heart_rate_data.finger_present;

    if (sample == NULL) {
        return;
    }

    /*
     * MAX30102 每个采样包含 red/ir。这里主要用 IR 做手指检测和心跳峰值检测。
     * red 目前缓存下来，后续可以用于血氧算法。
     */
    heart_rate_service_push_ir_value(sample->ir_value);
    ir_span = heart_rate_service_get_recent_ir_span();
    heart_rate_service_update_ambient_baseline(sample->ir_value, ir_span);
    ir_delta = heart_rate_service_get_ir_delta_from_ambient(sample->ir_value);

    data.red_value = sample->red_value;
    data.ir_value = sample->ir_value;
    data.waveform_span = ir_span;
    data.ir_delta = ir_delta;
    data.sample_timestamp_us = sample->timestamp_us;

    /*
     * 手指检测不是只看绝对 IR 值，还结合相对环境光的变化和窗口内波形起伏。
     * 这样可以降低环境光变化导致的误判。
     */
    finger_candidate =
        (sample->ir_value >= HEART_RATE_FINGER_IR_THRESHOLD) &&
        ((ir_delta >= HEART_RATE_FINGER_ENTER_DELTA) ||
         (ir_span >= HEART_RATE_READY_WAVEFORM_SPAN));

    if (finger_candidate) {
        if (s_high_signal_sample_count < UINT32_MAX) {
            s_high_signal_sample_count++;
        }
    } else {
        s_high_signal_sample_count = 0U;
    }

    if (finger_is_locked) {
        bool finger_release_candidate =
            (sample->ir_value < HEART_RATE_FINGER_IR_THRESHOLD) ||
            (ir_delta < HEART_RATE_FINGER_EXIT_DELTA) ||
            (ir_span < HEART_RATE_FINGER_EXIT_SPAN);

        if (finger_release_candidate) {
            if (s_low_signal_sample_count < UINT32_MAX) {
                s_low_signal_sample_count++;
            }
        } else {
            s_low_signal_sample_count = 0U;
        }

        data.finger_present = s_low_signal_sample_count < HEART_RATE_FINGER_RELEASE_SAMPLES;
    } else {
        s_low_signal_sample_count = 0U;
        data.finger_present = s_high_signal_sample_count >= HEART_RATE_FINGER_ENTER_SAMPLES;
    }

    data.signal_quality = heart_rate_service_evaluate_signal_quality(ir_span, data.ir_delta);
    data.is_data_valid = true;

    if (!data.finger_present) {
        if (s_low_signal_sample_count >= HEART_RATE_FINGER_RELEASE_SAMPLES) {
            heart_rate_service_handle_finger_removed(sample);
            s_high_signal_sample_count = 0U;
            return;
        }

        data = s_latest_heart_rate_data;
        data.red_value = sample->red_value;
        data.ir_value = sample->ir_value;
        data.waveform_span = ir_span;
        data.ir_delta = heart_rate_service_get_ir_delta_from_ambient(sample->ir_value);
        data.sample_timestamp_us = sample->timestamp_us;
        data.finger_present = false;
        data.has_heart_rate = false;
        data.is_measurement_ready = false;
        data.signal_quality = HEART_RATE_SIGNAL_QUALITY_NONE;
        data.confidence_percent = 0U;
        data.stable_beat_count = 0U;
        data.stable_bpm = 0.0f;
        data.is_data_valid = true;
        s_last_ready_timestamp_us = 0;
        heart_rate_service_store_data(&data);
        return;
    }

    s_low_signal_sample_count = 0U;

    if (!s_filter_initialized) {
        /* 第一次开始测量时初始化 DC 估计和滤波状态。 */
        heart_rate_service_reset_detection_state();
        s_filter_initialized = true;
        s_dc_estimate = (float)sample->ir_value;
        s_filtered_signal = 0.0f;
        s_previous_filtered_signal = 0.0f;
        heart_rate_service_push_ir_value(sample->ir_value);
        data.waveform_span = heart_rate_service_get_recent_ir_span();
    }

    s_dc_estimate += ((float)sample->ir_value - s_dc_estimate) * HEART_RATE_DC_ALPHA;
    ac_component = (float)sample->ir_value - s_dc_estimate;
    s_filtered_signal = s_previous_filtered_signal +
        ((ac_component - s_previous_filtered_signal) * HEART_RATE_FILTER_ALPHA);
    s_previous_filtered_signal = s_filtered_signal;
    s_signal_amplitude += ((fabsf(s_filtered_signal) - s_signal_amplitude) * HEART_RATE_AMPLITUDE_ALPHA);
    threshold = fmaxf(s_signal_amplitude * 0.5f, HEART_RATE_MIN_PEAK_THRESHOLD);

    data.finger_present = true;
    data.bpm = s_latest_heart_rate_data.bpm;
    data.average_bpm = s_latest_heart_rate_data.average_bpm;
    data.stable_bpm = s_latest_heart_rate_data.stable_bpm;
    data.has_heart_rate = s_latest_heart_rate_data.has_heart_rate;
    data.beat_timestamp_us = s_latest_heart_rate_data.beat_timestamp_us;
    data.stable_beat_count = s_stable_beat_count;

    if ((data.beat_timestamp_us > 0) &&
        ((sample->timestamp_us - data.beat_timestamp_us) > HEART_RATE_STALE_BEAT_TIMEOUT_US)) {
        data.bpm = 0.0f;
        data.average_bpm = 0.0f;
        data.stable_bpm = 0.0f;
        data.has_heart_rate = false;
        data.is_measurement_ready = false;
        data.confidence_percent = 0U;
        s_last_valid_bpm = 0.0f;
        s_stable_beat_count = 0U;
        s_stable_bpm = 0.0f;
        s_last_ready_timestamp_us = 0;
    }

    /*
     * 简单峰值检测：previous_signal_1 比左右两侧都高，并且超过动态阈值。
     * 两个相邻峰值的时间间隔换算成 BPM。
     */
    if ((data.signal_quality >= HEART_RATE_SIGNAL_QUALITY_WEAK) &&
        (s_previous_signal_1_timestamp_us > 0) &&
        (s_previous_signal_2_timestamp_us > 0) &&
        (s_previous_signal_1 > s_previous_signal_2) &&
        (s_previous_signal_1 >= s_filtered_signal) &&
        (s_previous_signal_1 > threshold)) {
        if (s_last_beat_timestamp_us > 0) {
            int64_t beat_interval_us = s_previous_signal_1_timestamp_us - s_last_beat_timestamp_us;
            if ((beat_interval_us >= HEART_RATE_MIN_INTERVAL_US) &&
                (beat_interval_us <= HEART_RATE_MAX_INTERVAL_US)) {
                float bpm = 60000000.0f / (float)beat_interval_us;
                if ((bpm >= HEART_RATE_MIN_VALID_BPM) && (bpm <= HEART_RATE_MAX_VALID_BPM)) {
                    float reference_bpm = (s_stable_bpm > 0.0f) ? s_stable_bpm : s_last_valid_bpm;
                    bool bpm_is_stable = true;
                    bool bpm_is_outlier = false;

                    if ((reference_bpm > 0.0f) &&
                        (fabsf(bpm - reference_bpm) > HEART_RATE_STABLE_BPM_JUMP_MAX)) {
                        bpm_is_stable = false;
                    }

                    if ((s_stable_bpm > 0.0f) &&
                        (fabsf(bpm - s_stable_bpm) > HEART_RATE_STABLE_BPM_OUTLIER_MAX)) {
                        bpm_is_outlier = true;
                    }

                    data.bpm = bpm;
                    if (bpm_is_outlier) {
                        data.has_heart_rate = (s_stable_bpm > 0.0f);
                        data.stable_bpm = s_stable_bpm;
                        data.beat_timestamp_us = s_latest_heart_rate_data.beat_timestamp_us;
                    } else if (bpm_is_stable) {
                        if (s_stable_beat_count < UINT8_MAX) {
                            s_stable_beat_count++;
                        }
                        s_last_valid_bpm = bpm;
                        data.has_heart_rate = true;
                        data.beat_timestamp_us = s_previous_signal_1_timestamp_us;
                        heart_rate_service_update_average_bpm(bpm, &data);

                        if (s_stable_beat_count >= (HEART_RATE_MIN_STABLE_BEATS - 1U)) {
                            s_stable_bpm = (data.average_bpm > 0.0f) ? data.average_bpm : bpm;
                        }

                        data.stable_bpm = s_stable_bpm;
                    } else {
                        s_stable_beat_count = 1U;
                        s_last_valid_bpm = bpm;
                        s_bpm_history_count = 0U;
                        s_bpm_history_index = 0U;
                        memset(s_bpm_history, 0, sizeof(s_bpm_history));
                        heart_rate_service_update_average_bpm(bpm, &data);
                        data.has_heart_rate = true;
                        data.beat_timestamp_us = s_previous_signal_1_timestamp_us;
                        data.stable_bpm = s_stable_bpm;
                    }
                }
            }
        }

        s_last_beat_timestamp_us = s_previous_signal_1_timestamp_us;
    }

    s_previous_signal_2 = s_previous_signal_1;
    s_previous_signal_2_timestamp_us = s_previous_signal_1_timestamp_us;
    s_previous_signal_1 = s_filtered_signal;
    s_previous_signal_1_timestamp_us = sample->timestamp_us;

    data.stable_beat_count = s_stable_beat_count;
    data.signal_quality = heart_rate_service_evaluate_signal_quality(ir_span, data.ir_delta);
    data.confidence_percent = heart_rate_service_calculate_confidence_percent(
        ir_span,
        data.ir_delta,
        data.stable_beat_count,
        data.has_heart_rate);
    data.is_measurement_ready = heart_rate_service_is_measurement_ready(
        data.finger_present,
        data.has_heart_rate,
        data.stable_beat_count,
        data.signal_quality,
        data.confidence_percent);

    if (data.is_measurement_ready) {
        s_last_ready_timestamp_us = data.sample_timestamp_us;
    } else if (heart_rate_service_can_hold_ready_state(&data)) {
        data.is_measurement_ready = true;
        data.stable_bpm = s_stable_bpm;
    } else {
        s_last_ready_timestamp_us = 0;
    }

    if (!data.is_measurement_ready) {
        data.stable_bpm = (data.has_heart_rate && (s_stable_bpm > 0.0f)) ? s_stable_bpm : 0.0f;
    }

    heart_rate_service_store_data(&data);
}

static void heart_rate_service_task(void *pv_parameters)
{
    TickType_t last_log_tick = 0;

    (void)pv_parameters;

    while (1) {
        max30102_driver_sample_t samples[HEART_RATE_MAX_SAMPLES_PER_READ] = { 0 };
        size_t sample_count = 0U;
        size_t index = 0U;
        /*
         * 后台任务周期性从 MAX30102 FIFO 取一批样本。
         * FIFO 可能一次有多条数据，所以这里按 sample_count 逐条处理。
         */
        esp_err_t ret = max30102_driver_read_samples(samples, HEART_RATE_MAX_SAMPLES_PER_READ, &sample_count);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "max30102_driver_read_samples failed: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(HEART_RATE_POLL_INTERVAL_MS));
            continue;
        }

        for (index = 0U; index < sample_count; index++) {
            heart_rate_service_process_sample(&samples[index]);
        }

        if ((xTaskGetTickCount() - last_log_tick) >= pdMS_TO_TICKS(HEART_RATE_LOG_INTERVAL_MS)) {
            heart_rate_service_data_t data = { 0 };

            last_log_tick = xTaskGetTickCount();
            heart_rate_service_get_data(&data);
            if (data.finger_present && data.is_measurement_ready) {
                ESP_LOGI(
                    TAG,
                    "heart rate ready bpm=%.1f stable=%.1f ir=%" PRIu32 " red=%" PRIu32 " span=%" PRIu32 " delta=%" PRIu32 " quality=%s conf=%u%%",
                    data.bpm,
                    data.stable_bpm,
                    data.ir_value,
                    data.red_value,
                    data.waveform_span,
                    data.ir_delta,
                    heart_rate_service_signal_quality_to_string(data.signal_quality),
                    data.confidence_percent);
            } else if (data.finger_present) {
                ESP_LOGI(
                    TAG,
                    "finger detected, collecting waveform ir=%" PRIu32 " span=%" PRIu32 " delta=%" PRIu32 " quality=%s stable_beats=%u conf=%u%%",
                    data.ir_value,
                    data.waveform_span,
                    data.ir_delta,
                    heart_rate_service_signal_quality_to_string(data.signal_quality),
                    data.stable_beat_count,
                    data.confidence_percent);
            } else {
                ESP_LOGI(
                    TAG,
                    "waiting for finger on MAX30102 ir=%" PRIu32 " span=%" PRIu32 " ambient=%" PRIu32 " delta=%" PRIu32,
                    data.ir_value,
                    data.waveform_span,
                    s_ambient_ir_baseline_valid ? s_ambient_ir_baseline : 0U,
                    data.ir_delta);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(HEART_RATE_POLL_INTERVAL_MS));
    }
}

esp_err_t heart_rate_service_init(void)
{
    esp_err_t ret = ESP_OK;

    if (s_is_initialized) {
        ESP_LOGW(TAG, "heart rate service already initialized");
        return ESP_OK;
    }

    memset(&s_latest_heart_rate_data, 0, sizeof(s_latest_heart_rate_data));
    heart_rate_service_reset_detection_state();
    s_low_signal_sample_count = 0U;

    ret = max30102_driver_init(&s_max30102_driver_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "max30102_driver_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;
    ESP_LOGI(TAG, "heart rate service initialized");
    return ESP_OK;
}

esp_err_t heart_rate_service_start(void)
{
    BaseType_t task_created = pdFALSE;

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_is_started) {
        ESP_LOGW(TAG, "heart rate service already started");
        return ESP_OK;
    }

    /* 创建心率后台任务，任务内会持续采样和更新 s_latest_heart_rate_data。 */
    task_created = xTaskCreate(
        heart_rate_service_task,
        HEART_RATE_TASK_NAME,
        HEART_RATE_TASK_STACK_SIZE,
        NULL,
        HEART_RATE_TASK_PRIORITY,
        NULL);
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate failed");
        return ESP_FAIL;
    }

    s_is_started = true;
    ESP_LOGI(TAG, "heart rate service started");
    return ESP_OK;
}

esp_err_t heart_rate_service_get_data(heart_rate_service_data_t *data)
{
    if (data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 显示服务等其他模块通过这个函数拿最新心率结果。 */
    taskENTER_CRITICAL(&s_heart_rate_data_lock);
    *data = s_latest_heart_rate_data;
    taskEXIT_CRITICAL(&s_heart_rate_data_lock);

    if (!data->is_data_valid) {
        return ESP_ERR_INVALID_STATE;
    }

    return ESP_OK;
}
