#ifndef MAX30102_DRIVER_H
#define MAX30102_DRIVER_H

#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_err.h"

/*
 * MAX30102 driver 只负责“把传感器原始值读出来”。
 *
 * 注意它不直接计算心率。心率算法在 heart_rate_service.c 里完成，
 * 这样可以把“硬件通信”和“信号处理”分开，后续换传感器或调算法会更清楚。
 */
typedef struct {
    /* MAX30102 挂在哪条 I2C 总线上，例如 I2C_NUM_0。 */
    i2c_port_t i2c_port;
    /* I2C SCL 时钟线。 */
    gpio_num_t scl_gpio;
    /* I2C SDA 数据线。 */
    gpio_num_t sda_gpio;
    /* 中断脚目前作为配置项保留，后续可改成中断触发采样。 */
    gpio_num_t int_gpio;
    /* I2C 频率，常用 100kHz 或 400kHz。 */
    uint32_t clock_hz;
    /* MAX30102 默认 7-bit I2C 地址通常是 0x57。 */
    uint8_t device_address;
} max30102_driver_config_t;

typedef struct {
    /* 红光 ADC 原始值。 */
    uint32_t red_value;
    /* 红外光 ADC 原始值，当前心率检测主要使用它。 */
    uint32_t ir_value;
    /* 采样时间戳，单位微秒，来自 esp_timer_get_time()。 */
    int64_t timestamp_us;
} max30102_driver_sample_t;

/* 配置 I2C、复位芯片、检查 PART_ID，然后写入 FIFO/LED/采样率等寄存器。 */
esp_err_t max30102_driver_init(const max30102_driver_config_t *config);

/* 清空 FIFO，通常在开始采样前调用，避免处理旧数据。 */
esp_err_t max30102_driver_flush_fifo(void);

/* 从 FIFO 批量读取若干组 red/ir 原始样本。 */
esp_err_t max30102_driver_read_samples(
    max30102_driver_sample_t *samples,
    size_t max_samples,
    size_t *sample_count);

#endif /* MAX30102_DRIVER_H */
