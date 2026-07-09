#ifndef JY61P_DRIVER_H
#define JY61P_DRIVER_H

#include <stdbool.h>
#include <stdint.h>

#include "jy61p_protocol.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"

/*
 * JY61P driver 是姿态传感器的“设备驱动层”。
 *
 * 对刚学 ESP32-S3 的人来说，可以这样理解：
 * - driver 负责和硬件通信，这里用的是 UART 串口；
 * - protocol 负责把 0x55 开头的一帧帧原始字节解析成加速度、角速度和角度；
 * - service 层再决定多久读一次、是否做校准、是否缓存给其他模块使用。
 */
typedef struct {
    /* 使用哪一个硬件 UART，例如 UART_NUM_1。 */
    uart_port_t uart_port;
    /* ESP32-S3 发给 JY61P 的线，连接到模块 RX。 */
    gpio_num_t tx_gpio;
    /* ESP32-S3 从 JY61P 接收的线，连接到模块 TX。 */
    gpio_num_t rx_gpio;
    /* 串口波特率，两端必须一致。 */
    uint32_t baud_rate;
    /* UART 驱动内部接收缓冲区，太小会丢帧。 */
    uint32_t rx_buffer_size;
    /* 这里只发送很短配置命令，所以可以为 0。 */
    uint32_t tx_buffer_size;
} jy61p_driver_config_t;

typedef jy61p_protocol_data_t jy61p_driver_data_t;

/* 初始化 UART 和协议解析器，必须先调用再 read。 */
esp_err_t jy61p_driver_init(const jy61p_driver_config_t *config);

/* 在 timeout_ms 内读取并解析出一帧有效姿态数据。 */
esp_err_t jy61p_driver_read(jy61p_driver_data_t *data, uint32_t timeout_ms);

/* 修改 ESP32-S3 这一侧 UART 波特率，用于服务层探测模块实际波特率。 */
esp_err_t jy61p_driver_set_baud_rate(uint32_t baud_rate);
uint32_t jy61p_driver_get_baud_rate(void);

/* 通过 JY61P 寄存器选择输出哪些数据帧，例如角度、角速度、加速度。 */
esp_err_t jy61p_driver_configure_output_content(uint16_t output_mask);

/* 读取 JY61P 寄存器块，调试传感器配置时很有用。 */
esp_err_t jy61p_driver_read_register_block(uint8_t start_register, uint16_t values[4], uint32_t timeout_ms);

#endif /* JY61P_DRIVER_H */
