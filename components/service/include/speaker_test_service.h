#ifndef SPEAKER_TEST_SERVICE_H
#define SPEAKER_TEST_SERVICE_H

#include "esp_err.h"

/*
 * 播放很轻的测试音，用来确认 MAX98357A 功放和喇叭接线是否正确。
 *
 * 这是临时硬件测试接口：单次播放函数内部会安装 I2S、播放短音、再卸载 I2S。
 * 后续接入正式语音功能时，可以删除 app_controller.c 里的调用。
 */
esp_err_t speaker_test_service_play_quiet_beep(void);

/* 创建后台任务：按 board_config.h 里的间隔重复播放低音量测试音。 */
esp_err_t speaker_test_service_start_periodic_beep(void);

#endif /* SPEAKER_TEST_SERVICE_H */
