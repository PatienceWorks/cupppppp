#include "speaker_test_service.h"

#include <stdint.h>

#include "audio_i2s_player.h"
#include "board_config.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SPEAKER_TEST_CHANNEL_COUNT          2U
#define SPEAKER_TEST_FRAMES_PER_CHUNK       128U
#define SPEAKER_TEST_TASK_NAME              "speaker_test"
#define SPEAKER_TEST_TASK_STACK_SIZE        4096U
#define SPEAKER_TEST_TASK_PRIORITY          3U

static const char *TAG = "speaker_test";

/*
 * 16 点正弦表，刚好适配 16 kHz 采样率下的 1 kHz 测试音。
 * 振幅来自 BOARD_SPEAKER_TEST_AMPLITUDE，当前约为 16-bit 满幅的 0.8%，声音很轻。
 */
static const int16_t s_sine_1khz_16_samples[16] = {
    0,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 383) / 1000,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 707) / 1000,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 924) / 1000,
    BOARD_SPEAKER_TEST_AMPLITUDE,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 924) / 1000,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 707) / 1000,
    (BOARD_SPEAKER_TEST_AMPLITUDE * 383) / 1000,
    0,
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 383) / 1000),
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 707) / 1000),
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 924) / 1000),
    -BOARD_SPEAKER_TEST_AMPLITUDE,
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 924) / 1000),
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 707) / 1000),
    -((BOARD_SPEAKER_TEST_AMPLITUDE * 383) / 1000)
};

static bool s_periodic_task_started = false;

esp_err_t speaker_test_service_play_quiet_beep(void)
{
    int16_t samples[SPEAKER_TEST_FRAMES_PER_CHUNK * SPEAKER_TEST_CHANNEL_COUNT] = { 0 };
    const uint32_t total_frames =
        (BOARD_SPEAKER_TEST_SAMPLE_RATE_HZ * BOARD_SPEAKER_TEST_DURATION_MS) / 1000U;
    uint32_t frames_written_total = 0U;
    i2s_chan_handle_t tx_handle = NULL;
    esp_err_t ret = ESP_OK;

    ret = audio_i2s_player_open(BOARD_SPEAKER_TEST_SAMPLE_RATE_HZ, SPEAKER_TEST_FRAMES_PER_CHUNK, &tx_handle);
    if (ret != ESP_OK) {
        return ret;
    }

    ESP_LOGD(
        TAG,
        "playing quiet speaker test: bclk=%d, lrclk=%d, dout=%d",
        (int)BOARD_AUDIO_I2S_BCLK_GPIO,
        (int)BOARD_AUDIO_I2S_LRCLK_GPIO,
        (int)BOARD_AUDIO_I2S_DOUT_GPIO);

    while (frames_written_total < total_frames) {
        const uint32_t remaining_frames = total_frames - frames_written_total;
        const uint32_t frames_this_chunk =
            remaining_frames > SPEAKER_TEST_FRAMES_PER_CHUNK ? SPEAKER_TEST_FRAMES_PER_CHUNK : remaining_frames;
        for (uint32_t frame = 0U; frame < frames_this_chunk; frame++) {
            const uint32_t sine_index = (frames_written_total + frame) % 16U;
            const int16_t sample = s_sine_1khz_16_samples[sine_index];

            samples[frame * 2U] = sample;
            samples[(frame * 2U) + 1U] = sample;
        }

        ret = audio_i2s_player_write_stereo_i16(tx_handle, samples, frames_this_chunk);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "audio_i2s_player_write_stereo_i16 failed: %s", esp_err_to_name(ret));
            break;
        }

        frames_written_total += frames_this_chunk;
    }

    /*
     * 结束前再送一小段静音，避免功放还抓着最后一段波形或输入飘动造成持续响。
     */
    if (ret == ESP_OK) {
        ret = audio_i2s_player_write_silence(tx_handle, BOARD_SPEAKER_TEST_SAMPLE_RATE_HZ, 200U);
    }

    audio_i2s_player_close(tx_handle);
    return ret;
}

static void speaker_test_service_task(void *pv_parameters)
{
    (void)pv_parameters;

    while (1) {
        esp_err_t ret = speaker_test_service_play_quiet_beep();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "quiet beep failed: %s", esp_err_to_name(ret));
        }

        vTaskDelay(pdMS_TO_TICKS(BOARD_SPEAKER_TEST_INTERVAL_MS));
    }
}

esp_err_t speaker_test_service_start_periodic_beep(void)
{
    BaseType_t task_created = pdFALSE;

    if (s_periodic_task_started) {
        return ESP_OK;
    }

    task_created = xTaskCreate(
        speaker_test_service_task,
        SPEAKER_TEST_TASK_NAME,
        SPEAKER_TEST_TASK_STACK_SIZE,
        NULL,
        SPEAKER_TEST_TASK_PRIORITY,
        NULL);
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "xTaskCreate failed");
        return ESP_FAIL;
    }

    s_periodic_task_started = true;
    ESP_LOGI(
        TAG,
        "periodic quiet beep started: tone=%uHz, duration=%ums, interval=%ums, amplitude=%d",
        (unsigned int)BOARD_SPEAKER_TEST_TONE_HZ,
        (unsigned int)BOARD_SPEAKER_TEST_DURATION_MS,
        (unsigned int)BOARD_SPEAKER_TEST_INTERVAL_MS,
        BOARD_SPEAKER_TEST_AMPLITUDE);
    return ESP_OK;
}
