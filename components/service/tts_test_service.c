#include "tts_test_service.h"

#include <stdint.h>

#include "audio_i2s_player.h"
#include "board_config.h"
#include "tts_sample_data.h"

#include "esp_log.h"

#define TTS_TEST_CHANNEL_COUNT              2U
#define TTS_TEST_FRAMES_PER_CHUNK           128U
#define TTS_TEST_VOLUME_NUMERATOR           55
#define TTS_TEST_VOLUME_DENOMINATOR         1000

static const char *TAG = "tts_test";

static int16_t tts_test_service_scale_sample(int16_t sample)
{
    int32_t scaled = ((int32_t)sample * TTS_TEST_VOLUME_NUMERATOR) / TTS_TEST_VOLUME_DENOMINATOR;

    if (scaled > INT16_MAX) {
        return INT16_MAX;
    }
    if (scaled < INT16_MIN) {
        return INT16_MIN;
    }

    return (int16_t)scaled;
}

esp_err_t tts_test_service_play_once(void)
{
    int16_t stereo_samples[TTS_TEST_FRAMES_PER_CHUNK * TTS_TEST_CHANNEL_COUNT] = { 0 };
    uint32_t sample_index = 0U;
    i2s_chan_handle_t tx_handle = NULL;
    esp_err_t ret = ESP_OK;

    ret = audio_i2s_player_open(TTS_SAMPLE_RATE_HZ, TTS_TEST_FRAMES_PER_CHUNK, &tx_handle);
    if (ret != ESP_OK) {
        return ret;
    }

    ESP_LOGI(
        TAG,
        "playing local TTS sample: samples=%u, sample_rate=%uHz, volume=%d.%d%%",
        (unsigned int)g_tts_sample_count,
        (unsigned int)TTS_SAMPLE_RATE_HZ,
        TTS_TEST_VOLUME_NUMERATOR / 10,
        TTS_TEST_VOLUME_NUMERATOR % 10);

    while (sample_index < g_tts_sample_count) {
        const uint32_t remaining_samples = (uint32_t)(g_tts_sample_count - sample_index);
        const uint32_t samples_this_chunk =
            remaining_samples > TTS_TEST_FRAMES_PER_CHUNK ? TTS_TEST_FRAMES_PER_CHUNK : remaining_samples;

        for (uint32_t frame = 0U; frame < samples_this_chunk; frame++) {
            const int16_t sample = tts_test_service_scale_sample(g_tts_sample_data[sample_index + frame]);

            stereo_samples[frame * 2U] = sample;
            stereo_samples[(frame * 2U) + 1U] = sample;
        }

        ret = audio_i2s_player_write_stereo_i16(tx_handle, stereo_samples, samples_this_chunk);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "audio_i2s_player_write_stereo_i16 failed: %s", esp_err_to_name(ret));
            break;
        }

        sample_index += samples_this_chunk;
    }

    if (ret == ESP_OK) {
        ret = audio_i2s_player_write_silence(tx_handle, TTS_SAMPLE_RATE_HZ, 200U);
    }

    audio_i2s_player_close(tx_handle);
    return ret;
}
