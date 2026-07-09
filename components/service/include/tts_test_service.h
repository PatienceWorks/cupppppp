#ifndef TTS_TEST_SERVICE_H
#define TTS_TEST_SERVICE_H

#include "esp_err.h"

/*
 * 播放一段本地生成的中文 TTS 测试语音。
 *
 * 当前语音内容是：“你好，我是小智，语音输出测试正常。”
 * 这个接口只用于验证文字转语音播放效果，后续接云端 AI 小智时，
 * 可以把这里的本地数组替换成服务器返回的 PCM 音频流。
 */
esp_err_t tts_test_service_play_once(void);

#endif /* TTS_TEST_SERVICE_H */
