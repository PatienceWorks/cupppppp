#include "audio_i2s_player.h"

#include "board_config.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"

#define AUDIO_I2S_CHANNEL_COUNT             2U
#define AUDIO_I2S_DEFAULT_DMA_DESC_NUM      4U
#define AUDIO_I2S_SILENCE_FRAMES_PER_CHUNK 128U
#define AUDIO_I2S_WRITE_TIMEOUT_MS          1000U

static const char *TAG = "audio_i2s";

esp_err_t audio_i2s_player_open(uint32_t sample_rate_hz, uint32_t dma_frame_num, i2s_chan_handle_t *tx_handle)
{
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(BOARD_AUDIO_I2S_PORT, I2S_ROLE_MASTER);
    const i2s_std_config_t std_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate_hz),
        /*
         * 商家 Arduino 示例使用 I2S_COMM_FORMAT_I2S | I2S_COMM_FORMAT_I2S_MSB。
         * 在 ESP-IDF 5.x 新 API 中，对应使用 Philips 标准 I2S slot：
         * WS 边沿后延迟 1 bit，MSB first，适配 MAX98357A。
         */
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_AUDIO_I2S_BCLK_GPIO,
            .ws = BOARD_AUDIO_I2S_LRCLK_GPIO,
            .dout = BOARD_AUDIO_I2S_DOUT_GPIO,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    esp_err_t ret = ESP_OK;

    if ((tx_handle == NULL) || (sample_rate_hz == 0U) || (dma_frame_num == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    *tx_handle = NULL;

    channel_config.dma_desc_num = AUDIO_I2S_DEFAULT_DMA_DESC_NUM;
    channel_config.dma_frame_num = dma_frame_num;
    channel_config.auto_clear = true;

    ret = i2s_new_channel(&channel_config, tx_handle, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = i2s_channel_init_std_mode(*tx_handle, &std_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode failed: %s", esp_err_to_name(ret));
        i2s_del_channel(*tx_handle);
        *tx_handle = NULL;
        return ret;
    }

    ret = i2s_channel_enable(*tx_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_enable failed: %s", esp_err_to_name(ret));
        i2s_del_channel(*tx_handle);
        *tx_handle = NULL;
        return ret;
    }

    return ESP_OK;
}

esp_err_t audio_i2s_player_write_stereo_i16(
    i2s_chan_handle_t tx_handle,
    const int16_t *interleaved_stereo_samples,
    size_t frame_count)
{
    size_t bytes_written = 0U;
    const size_t bytes_to_write = frame_count * AUDIO_I2S_CHANNEL_COUNT * sizeof(int16_t);
    esp_err_t ret = ESP_OK;

    if ((tx_handle == NULL) || (interleaved_stereo_samples == NULL) || (frame_count == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    ret = i2s_channel_write(
        tx_handle,
        interleaved_stereo_samples,
        bytes_to_write,
        &bytes_written,
        pdMS_TO_TICKS(AUDIO_I2S_WRITE_TIMEOUT_MS));
    if (ret != ESP_OK) {
        return ret;
    }
    if (bytes_written != bytes_to_write) {
        ESP_LOGW(TAG, "i2s write incomplete: %u/%u bytes", (unsigned int)bytes_written, (unsigned int)bytes_to_write);
        return ESP_ERR_TIMEOUT;
    }

    return ESP_OK;
}

esp_err_t audio_i2s_player_write_silence(
    i2s_chan_handle_t tx_handle,
    uint32_t sample_rate_hz,
    uint32_t duration_ms)
{
    int16_t silence[AUDIO_I2S_SILENCE_FRAMES_PER_CHUNK * AUDIO_I2S_CHANNEL_COUNT] = { 0 };
    const uint32_t total_frames = (sample_rate_hz * duration_ms) / 1000U;
    uint32_t frames_written_total = 0U;

    if ((tx_handle == NULL) || (sample_rate_hz == 0U)) {
        return ESP_ERR_INVALID_ARG;
    }

    while (frames_written_total < total_frames) {
        const uint32_t remaining_frames = total_frames - frames_written_total;
        const uint32_t frames_this_chunk =
            remaining_frames > AUDIO_I2S_SILENCE_FRAMES_PER_CHUNK ?
                AUDIO_I2S_SILENCE_FRAMES_PER_CHUNK :
                remaining_frames;
        esp_err_t ret = audio_i2s_player_write_stereo_i16(tx_handle, silence, frames_this_chunk);

        if (ret != ESP_OK) {
            return ret;
        }

        frames_written_total += frames_this_chunk;
    }

    return ESP_OK;
}

void audio_i2s_player_close(i2s_chan_handle_t tx_handle)
{
    if (tx_handle == NULL) {
        return;
    }

    i2s_channel_disable(tx_handle);
    i2s_del_channel(tx_handle);
}
