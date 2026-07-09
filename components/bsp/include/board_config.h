#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/spi_master.h"
#include "driver/uart.h"

/*
 * board_config.h 是“板级配置文件”。
 *
 * 初学时建议记住：所有 GPIO、外设端口号、I2C 地址、波特率等硬件绑定，
 * 都优先集中写在这里。业务代码不要到处散落 GPIO_NUM_x，否则后面改板子会很痛苦。
 */

/* PCA9685A 是 I2C 舵机 PWM 扩展板，两个舵机信号从它的 CH0/CH1 输出。 */
#define BOARD_PCA9685_I2C_PORT              I2C_NUM_1
#define BOARD_PCA9685_I2C_SDA_GPIO          GPIO_NUM_15
#define BOARD_PCA9685_I2C_SCL_GPIO          GPIO_NUM_16
#define BOARD_PCA9685_I2C_CLOCK_HZ          400000U
#define BOARD_PCA9685_I2C_ADDRESS           0x40U
#define BOARD_PCA9685_SERVO_1_CHANNEL       0U
#define BOARD_PCA9685_SERVO_2_CHANNEL       1U
#define BOARD_SERVO_PWM_FREQUENCY_HZ        50U
#define BOARD_SERVO_PERIOD_US               20000U
#define BOARD_SERVO_MIN_PULSE_US            1000U
#define BOARD_SERVO_MAX_PULSE_US            2000U
#define BOARD_SERVO_MAX_ANGLE_DEG           180U

/* JY61P 使用 UART。注意 TX/RX 是从 ESP32-S3 视角命名的。 */
#define BOARD_JY61P_UART_PORT               UART_NUM_1
#define BOARD_JY61P_UART_TX_GPIO            GPIO_NUM_17
#define BOARD_JY61P_UART_RX_GPIO            GPIO_NUM_18
#define BOARD_JY61P_UART_BAUD_RATE          115200U
#define BOARD_JY61P_UART_RX_BUFFER_SIZE     256U
#define BOARD_JY61P_UART_TX_BUFFER_SIZE     0U

/* MAX30102 使用独立 I2C0，避免和舵机驱动板共用总线时互相影响。 */
#define BOARD_MAX30102_I2C_PORT             I2C_NUM_0
#define BOARD_MAX30102_I2C_SCL_GPIO         GPIO_NUM_2
#define BOARD_MAX30102_I2C_SDA_GPIO         GPIO_NUM_1
#define BOARD_MAX30102_I2C_CLOCK_HZ         400000U
#define BOARD_MAX30102_I2C_ADDRESS          0x57U
#define BOARD_MAX30102_INT_GPIO             GPIO_NUM_7

/*
 * ST7735 TFT 使用 SPI2_HOST。
 * 这块 1.8 寸屏通常只需要 MOSI/SCLK/CS/DC/RST/BL，不需要 MISO。
 */
#define BOARD_TFT_SPI_HOST                  SPI2_HOST
#define BOARD_TFT_SPI_SCLK_GPIO             GPIO_NUM_12
#define BOARD_TFT_SPI_MOSI_GPIO             GPIO_NUM_11
#define BOARD_TFT_SPI_CS_GPIO               GPIO_NUM_10
#define BOARD_TFT_DC_GPIO                   GPIO_NUM_13
#define BOARD_TFT_RST_GPIO                  GPIO_NUM_14
#define BOARD_TFT_BL_GPIO                   GPIO_NUM_21
#define BOARD_TFT_SPI_CLOCK_HZ              20000000U
#define BOARD_TFT_WIDTH                     128U
#define BOARD_TFT_HEIGHT                    160U
#define BOARD_TFT_X_OFFSET                  0U
#define BOARD_TFT_Y_OFFSET                  0U
#define BOARD_TFT_MADCTL                    0x00U
#define BOARD_TFT_BACKLIGHT_ACTIVE_LEVEL    1U

/* HX711 只需要两根数字线：DOUT 输入、SCK 输出。驱动后续实现时会用到。 */
#define BOARD_HX711_DOUT_GPIO               GPIO_NUM_8
#define BOARD_HX711_SCK_GPIO                GPIO_NUM_9

/*
 * I2S 音频引脚。
 * MAX98357A 功放使用 BCLK/LRCLK/DOUT；INMP441 麦克风使用 BCLK/LRCLK/DIN。
 */
#define BOARD_AUDIO_I2S_PORT                0
#define BOARD_AUDIO_I2S_BCLK_GPIO           GPIO_NUM_38
#define BOARD_AUDIO_I2S_LRCLK_GPIO          GPIO_NUM_39
#define BOARD_AUDIO_I2S_DOUT_GPIO           GPIO_NUM_40
#define BOARD_AUDIO_I2S_DIN_GPIO            GPIO_NUM_41

/* 上电喇叭测试音：低音量、短时间，只用于确认 MAX98357A 和喇叭能响。 */
#define BOARD_SPEAKER_TEST_SAMPLE_RATE_HZ   16000U
#define BOARD_SPEAKER_TEST_TONE_HZ          1000U
#define BOARD_SPEAKER_TEST_DURATION_MS      120U
#define BOARD_SPEAKER_TEST_AMPLITUDE        250
#define BOARD_SPEAKER_TEST_INTERVAL_MS      1000U

#endif /* BOARD_CONFIG_H */
