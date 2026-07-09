#ifndef POSTURE_SERVICE_H
#define POSTURE_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/*
 * posture_service 对外提供“最新姿态数据”。
 *
 * service 层会在后台任务中不断读取 JY61P，并把最新结果缓存起来。
 * 其他模块只需要调用 posture_service_get_data()，不用关心 UART 和协议解析细节。
 */
typedef struct {
    /* 加速度，单位 g。has_accel_data 为 true 时才代表本次数据有效。 */
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    bool has_accel_data;
    int64_t accel_timestamp_us;

    /* 角速度，单位 deg/s。 */
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    bool has_gyro_data;
    int64_t gyro_timestamp_us;

    /* 欧拉角，单位 deg。当前服务会在上电后捕获零点并输出相对角度。 */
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

/* 初始化 UART 和 JY61P 驱动。 */
esp_err_t posture_service_init(void);

/* 创建后台 FreeRTOS 任务，开始持续读取姿态数据。 */
esp_err_t posture_service_start(void);

/* 读取 service 缓存的最新姿态数据。 */
esp_err_t posture_service_get_data(posture_service_data_t *data);

#endif /* POSTURE_SERVICE_H */
