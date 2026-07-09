#include "app_controller.h"

#include "heart_rate_service.h"
#include "posture_display_service.h"
#include "posture_service.h"
#include "speaker_test_service.h"
#include "tts_test_service.h"

#include "esp_log.h"

static const char *TAG = "app_controller";

/*
 * app_controller 是整个应用的“启动编排层”。
 *
 * 初学 ESP32-S3 时可以把工程理解成三层：
 * 1. drivers：直接和芯片/模块通信，例如 UART、I2C、SPI。
 * 2. service：把驱动数据加工成业务数据，例如姿态、心率、显示。
 * 3. app：决定这些 service 按什么顺序启动，以及失败时怎么处理。
 */
esp_err_t app_controller_start(void)
{
    esp_err_t ret = ESP_OK;

    /*
     * 播放一段本地中文 TTS 测试语音，用来确认文字语音输出效果。
     * 这不是核心功能，失败时只打印警告，后面的姿态/心率/显示继续启动。
     */
    ret = tts_test_service_play_once();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "tts test playback failed, continuing: %s", esp_err_to_name(ret));
    }

    /*
     * 姿态服务依赖 JY61P 串口数据，是系统核心输入之一。
     * init() 负责初始化硬件/驱动，start() 负责创建 FreeRTOS 任务开始循环读取。
     */
    ret = posture_service_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "posture_service_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = posture_service_start();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "posture_service_start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    /*
     * 心率服务依赖 MAX30102 I2C 传感器。
     * 它会在后台任务里不断采样、滤波、判断手指状态并计算稳定 BPM。
     */
    ret = heart_rate_service_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "heart_rate_service_init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = heart_rate_service_start();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "heart_rate_service_start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    /*
     * 显示服务只负责把已有数据画到 TFT。
     * 屏幕不是系统核心传感器，所以这里设计成：显示失败时继续运行其他功能。
     */
    ret = posture_display_service_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "posture_display_service_init failed, continuing without display: %s", esp_err_to_name(ret));
        ESP_LOGI(TAG, "app controller started without posture display");
        return ESP_OK;
    }

    ret = posture_display_service_start();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "posture_display_service_start failed, continuing without display: %s", esp_err_to_name(ret));
        ESP_LOGI(TAG, "app controller started without posture display");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "app controller started");
    return ESP_OK;
}
