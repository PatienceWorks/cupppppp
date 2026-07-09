#ifndef HEART_RATE_SERVICE_H
#define HEART_RATE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* 心率信号质量。显示层会用它判断当前数据是否值得展示。 */
typedef enum {
    HEART_RATE_SIGNAL_QUALITY_NONE = 0,
    HEART_RATE_SIGNAL_QUALITY_WEAK,
    HEART_RATE_SIGNAL_QUALITY_FAIR,
    HEART_RATE_SIGNAL_QUALITY_GOOD,
} heart_rate_signal_quality_t;

/*
 * heart_rate_service_data_t 是 MAX30102 处理后的业务数据。
 *
 * 驱动层只提供 red/ir 原始采样；service 层负责手指检测、滤波、峰值检测、
 * BPM 计算、稳定性判断和置信度估计。
 */
typedef struct {
    /* 最近一次计算出来的瞬时心率。 */
    float bpm;

    /* 对多个心跳周期做过简单去极值平均后的心率。 */
    float average_bpm;

    /* 更适合显示给用户的稳定心率。 */
    float stable_bpm;

    /* MAX30102 的原始红光和红外光采样值。 */
    uint32_t ir_value;
    uint32_t red_value;

    /* 用于判断手指接触和波形质量的辅助指标。 */
    uint32_t waveform_span;
    uint32_t ir_delta;
    uint8_t confidence_percent;
    uint8_t stable_beat_count;
    heart_rate_signal_quality_t signal_quality;
    bool finger_present;
    bool has_heart_rate;
    bool is_measurement_ready;
    int64_t sample_timestamp_us;
    int64_t beat_timestamp_us;
    bool is_data_valid;
} heart_rate_service_data_t;

/* 初始化 MAX30102 驱动和心率算法状态。 */
esp_err_t heart_rate_service_init(void);

/* 创建后台 FreeRTOS 任务，开始周期性采样和计算心率。 */
esp_err_t heart_rate_service_start(void);

/* 读取缓存的最新心率数据。 */
esp_err_t heart_rate_service_get_data(heart_rate_service_data_t *data);

#endif /* HEART_RATE_SERVICE_H */
