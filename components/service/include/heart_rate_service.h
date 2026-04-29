#ifndef HEART_RATE_SERVICE_H
#define HEART_RATE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    HEART_RATE_SIGNAL_QUALITY_NONE = 0,
    HEART_RATE_SIGNAL_QUALITY_WEAK,
    HEART_RATE_SIGNAL_QUALITY_FAIR,
    HEART_RATE_SIGNAL_QUALITY_GOOD,
} heart_rate_signal_quality_t;

typedef struct {
    float bpm;
    float average_bpm;
    float stable_bpm;
    uint32_t ir_value;
    uint32_t red_value;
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

esp_err_t heart_rate_service_init(void);
esp_err_t heart_rate_service_start(void);
esp_err_t heart_rate_service_get_data(heart_rate_service_data_t *data);

#endif /* HEART_RATE_SERVICE_H */
