#ifndef POSTURE_SERVICE_H
#define POSTURE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    bool has_accel_data;
    int64_t accel_timestamp_us;
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    bool has_gyro_data;
    int64_t gyro_timestamp_us;
    float roll_deg;
    float pitch_deg;
    float yaw_deg;
    bool has_angle_data;
    int64_t angle_timestamp_us;
    float temperature_c;
    int64_t timestamp_us;
    bool is_data_valid;
    uint8_t last_frame_type;
} posture_service_data_t;

esp_err_t posture_service_init(void);
esp_err_t posture_service_start(void);
esp_err_t posture_service_get_data(posture_service_data_t *data);

#endif /* POSTURE_SERVICE_H */
