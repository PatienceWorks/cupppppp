#include "app_controller.h"

#include "heart_rate_service.h"
#include "posture_display_service.h"
#include "posture_service.h"

#include "esp_log.h"

static const char *TAG = "app_controller";

esp_err_t app_controller_start(void)
{
    esp_err_t ret = ESP_OK;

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

    ret = posture_display_service_init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "posture_display_service_init failed, continuing without OLED: %s", esp_err_to_name(ret));
        ESP_LOGI(TAG, "app controller started without posture display");
        return ESP_OK;
    }

    ret = posture_display_service_start();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "posture_display_service_start failed, continuing without OLED: %s", esp_err_to_name(ret));
        ESP_LOGI(TAG, "app controller started without posture display");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "app controller started");
    return ESP_OK;
}
