#ifndef POSTURE_DISPLAY_SERVICE_H
#define POSTURE_DISPLAY_SERVICE_H

#include "esp_err.h"

/*
 * 显示服务负责把业务数据画到 ST7735 TFT 屏幕。
 *
 * 目前主要显示心率状态/数值。显示屏属于输出设备，所以 app 层允许它初始化失败
 * 后继续运行姿态和心率服务。
 */
esp_err_t posture_display_service_init(void);
esp_err_t posture_display_service_start(void);

#endif /* POSTURE_DISPLAY_SERVICE_H */
