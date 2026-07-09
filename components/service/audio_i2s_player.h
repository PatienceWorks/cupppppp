#ifndef AUDIO_I2S_PLAYER_H
#define AUDIO_I2S_PLAYER_H

#include <stddef.h>
#include <stdint.h>

#include "driver/i2s_std.h"
#include "esp_err.h"

/*
 * MAX98357A 播放侧的 I2S 小工具。
 *
 * 商家示例使用的是标准 I2S/Philips 时序、16-bit、stereo、linear PCM。
 * 这里把 I2S 通道创建、写入和关闭集中封装，避免 TTS 和蜂鸣测试各写一份。
 */
esp_err_t audio_i2s_player_open(uint32_t sample_rate_hz, uint32_t dma_frame_num, i2s_chan_handle_t *tx_handle);
esp_err_t audio_i2s_player_write_stereo_i16(
    i2s_chan_handle_t tx_handle,
    const int16_t *interleaved_stereo_samples,
    size_t frame_count);
esp_err_t audio_i2s_player_write_silence(
    i2s_chan_handle_t tx_handle,
    uint32_t sample_rate_hz,
    uint32_t duration_ms);
void audio_i2s_player_close(i2s_chan_handle_t tx_handle);

#endif /* AUDIO_I2S_PLAYER_H */
