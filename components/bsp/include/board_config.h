#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/uart.h"

#define BOARD_SERVO_SIGNAL_GPIO             GPIO_NUM_4
#define BOARD_SERVO_TIMEBASE_RESOLUTION_HZ  1000000U
#define BOARD_SERVO_PERIOD_US               20000U
#define BOARD_SERVO_MIN_PULSE_US            1000U
#define BOARD_SERVO_MAX_PULSE_US            2000U
#define BOARD_SERVO_MAX_ANGLE_DEG           180U

#define BOARD_JY61P_UART_PORT               UART_NUM_1
#define BOARD_JY61P_UART_TX_GPIO            GPIO_NUM_17
#define BOARD_JY61P_UART_RX_GPIO            GPIO_NUM_18
#define BOARD_JY61P_UART_BAUD_RATE          115200U
#define BOARD_JY61P_UART_RX_BUFFER_SIZE     256U
#define BOARD_JY61P_UART_TX_BUFFER_SIZE     0U

#define BOARD_MAX30102_I2C_PORT             I2C_NUM_0
#define BOARD_MAX30102_I2C_SCL_GPIO         GPIO_NUM_2
#define BOARD_MAX30102_I2C_SDA_GPIO         GPIO_NUM_1
#define BOARD_MAX30102_I2C_CLOCK_HZ         400000U
#define BOARD_MAX30102_I2C_ADDRESS          0x57U
#define BOARD_MAX30102_INT_GPIO             GPIO_NUM_7

#define BOARD_OLED_I2C_PORT                 I2C_NUM_1
#define BOARD_OLED_I2C_SCL_GPIO             GPIO_NUM_9
#define BOARD_OLED_I2C_SDA_GPIO             GPIO_NUM_8
#define BOARD_OLED_I2C_CLOCK_HZ             400000U
#define BOARD_OLED_I2C_ADDRESS              0x3CU
#define BOARD_OLED_WIDTH                    128U
#define BOARD_OLED_HEIGHT                   64U

#endif /* BOARD_CONFIG_H */
