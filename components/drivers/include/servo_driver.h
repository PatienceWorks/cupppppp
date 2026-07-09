#ifndef SERVO_DRIVER_H
#define SERVO_DRIVER_H

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

/*
 * 旧版直连舵机驱动：使用 ESP32-S3 自带 MCPWM 外设直接输出 PWM。
 *
 * 当前硬件方案已经改为 PCA9685A 舵机驱动板，舵机信号应从 PCA9685A 的
 * CH0/CH1 输出，而不是直接占用 ESP32-S3 GPIO。
 * 这个文件保留作学习/备用：如果以后需要直连单个舵机，可以参考 MCPWM 的写法。
 */
typedef struct {
    /* 直连舵机信号脚。当前新板方案不使用这个 GPIO。 */
    gpio_num_t signal_gpio;
    /* MCPWM 计数分辨率，例如 1MHz 表示 1 tick = 1us。 */
    uint32_t timebase_resolution_hz;
    /* 舵机周期，常见模拟舵机为 20ms，也就是 50Hz。 */
    uint32_t period_us;
    /* 最小/最大脉宽决定舵机角度范围。 */
    uint32_t min_pulse_us;
    uint32_t max_pulse_us;
    /* 角度上限，常见为 180 度。 */
    uint32_t max_angle_deg;
} servo_driver_config_t;

/* 初始化 MCPWM 定时器、比较器和输出 GPIO。 */
esp_err_t servo_driver_init(const servo_driver_config_t *config);

/* 修改 PWM 高电平脉宽，从而控制舵机角度。 */
esp_err_t servo_driver_set_angle(uint32_t angle_deg);

#endif /* SERVO_DRIVER_H */
