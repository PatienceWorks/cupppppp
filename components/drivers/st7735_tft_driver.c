#include "st7735_tft_driver.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/*
 * ST7735 是 SPI TFT 控制器。
 * 命令和数据共用 MOSI/SCLK/CS 三根 SPI 线，额外用 DC 脚区分“命令”还是“数据”。
 */
#define ST7735_CMD_SWRESET                  0x01U
#define ST7735_CMD_SLPOUT                   0x11U
#define ST7735_CMD_NORON                    0x13U
#define ST7735_CMD_INVOFF                   0x20U
#define ST7735_CMD_CASET                    0x2AU
#define ST7735_CMD_RASET                    0x2BU
#define ST7735_CMD_RAMWR                    0x2CU
#define ST7735_CMD_MADCTL                   0x36U
#define ST7735_CMD_COLMOD                   0x3AU
#define ST7735_CMD_FRMCTR1                  0xB1U
#define ST7735_CMD_FRMCTR2                  0xB2U
#define ST7735_CMD_FRMCTR3                  0xB3U
#define ST7735_CMD_INVCTR                   0xB4U
#define ST7735_CMD_PWCTR1                   0xC0U
#define ST7735_CMD_PWCTR2                   0xC1U
#define ST7735_CMD_PWCTR3                   0xC2U
#define ST7735_CMD_PWCTR4                   0xC3U
#define ST7735_CMD_PWCTR5                   0xC4U
#define ST7735_CMD_VMCTR1                   0xC5U
#define ST7735_CMD_GMCTRP1                  0xE0U
#define ST7735_CMD_GMCTRN1                  0xE1U
#define ST7735_CMD_DISPON                   0x29U

#define ST7735_WIDTH                        128U
#define ST7735_HEIGHT                       160U
#define ST7735_BYTES_PER_PIXEL              2U
#define ST7735_BUFFER_SIZE                  (ST7735_WIDTH * ST7735_HEIGHT * ST7735_BYTES_PER_PIXEL)
#define ST7735_CHAR_SCALE                   2U
#define ST7735_GLYPH_WIDTH                  5U
#define ST7735_GLYPH_HEIGHT                 7U
#define ST7735_CHAR_WIDTH                   12U
#define ST7735_CHAR_HEIGHT                  16U
#define ST7735_COLOR_BLACK                  0x0000U
#define ST7735_COLOR_WHITE                  0xFFFFU

static const char *TAG = "st7735_driver";

static st7735_tft_driver_config_t s_tft_config;
static spi_device_handle_t s_spi_device = NULL;
static bool s_is_initialized = false;
static WORD_ALIGNED_ATTR uint8_t s_framebuffer[ST7735_BUFFER_SIZE];

/* ESP-IDF 用 GPIO_NUM_NC 表示不连接，所以这里先判断 GPIO 是否真实可用。 */
static bool st7735_tft_driver_is_gpio_valid(gpio_num_t gpio)
{
    return (gpio >= GPIO_NUM_0) && (gpio < GPIO_NUM_MAX);
}

static esp_err_t st7735_tft_driver_configure_gpio(const st7735_tft_driver_config_t *config)
{
    uint64_t pin_bit_mask = 0ULL;
    gpio_config_t io_config = { 0 };

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (st7735_tft_driver_is_gpio_valid(config->dc_gpio)) {
        pin_bit_mask |= (1ULL << config->dc_gpio);
    }
    if (st7735_tft_driver_is_gpio_valid(config->rst_gpio)) {
        pin_bit_mask |= (1ULL << config->rst_gpio);
    }
    if (st7735_tft_driver_is_gpio_valid(config->bl_gpio)) {
        pin_bit_mask |= (1ULL << config->bl_gpio);
    }

    if (pin_bit_mask == 0ULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* DC/RST/BL 都是普通输出脚，不需要上下拉和中断。 */
    io_config.pin_bit_mask = pin_bit_mask;
    io_config.mode = GPIO_MODE_OUTPUT;
    io_config.pull_up_en = GPIO_PULLUP_DISABLE;
    io_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_config.intr_type = GPIO_INTR_DISABLE;

    return gpio_config(&io_config);
}

static esp_err_t st7735_tft_driver_write_command(uint8_t command)
{
    spi_transaction_t transaction = { 0 };

    if (s_spi_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /* DC=0 表示接下来发的是 ST7735 命令字。 */
    ESP_ERROR_CHECK(gpio_set_level(s_tft_config.dc_gpio, 0));
    transaction.length = 8U;
    transaction.tx_buffer = &command;

    return spi_device_polling_transmit(s_spi_device, &transaction);
}

static esp_err_t st7735_tft_driver_write_data(const uint8_t *data, size_t length)
{
    spi_transaction_t transaction = { 0 };

    if (s_spi_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if ((data == NULL) || (length == 0U)) {
        return ESP_OK;
    }

    /* DC=1 表示接下来发的是命令参数或像素数据。 */
    ESP_ERROR_CHECK(gpio_set_level(s_tft_config.dc_gpio, 1));
    transaction.length = length * 8U;
    transaction.tx_buffer = data;

    return spi_device_polling_transmit(s_spi_device, &transaction);
}

static esp_err_t st7735_tft_driver_write_command_data(
    uint8_t command,
    const uint8_t *data,
    size_t data_length)
{
    esp_err_t ret = st7735_tft_driver_write_command(command);
    if (ret != ESP_OK) {
        return ret;
    }

    return st7735_tft_driver_write_data(data, data_length);
}

static esp_err_t st7735_tft_driver_reset(const st7735_tft_driver_config_t *config)
{
    if ((config == NULL) || !st7735_tft_driver_is_gpio_valid(config->rst_gpio)) {
        return ESP_OK;
    }

    /* TFT 硬复位时序：高 -> 低 -> 高，每一步都留一点时间。 */
    ESP_ERROR_CHECK(gpio_set_level(config->rst_gpio, 1));
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_ERROR_CHECK(gpio_set_level(config->rst_gpio, 0));
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_ERROR_CHECK(gpio_set_level(config->rst_gpio, 1));
    vTaskDelay(pdMS_TO_TICKS(120));

    return ESP_OK;
}

static esp_err_t st7735_tft_driver_init_spi(const st7735_tft_driver_config_t *config)
{
    esp_err_t ret = ESP_OK;
    spi_bus_config_t bus_config = { 0 };
    spi_device_interface_config_t device_config = { 0 };

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /*
     * SPI 总线配置只描述共享的 SCLK/MOSI/MISO 等线；
     * 具体某个设备的 CS、频率、模式在 device_config 里设置。
     */
    bus_config.mosi_io_num = config->mosi_gpio;
    bus_config.miso_io_num = GPIO_NUM_NC;
    bus_config.sclk_io_num = config->sclk_gpio;
    bus_config.quadwp_io_num = GPIO_NUM_NC;
    bus_config.quadhd_io_num = GPIO_NUM_NC;
    bus_config.max_transfer_sz = ST7735_BUFFER_SIZE;

    ret = spi_bus_initialize(config->spi_host, &bus_config, SPI_DMA_CH_AUTO);
    if (ret == ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "SPI bus already initialized, reusing host %d", (int)config->spi_host);
        ret = ESP_OK;
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(ret));
        return ret;
    }

    device_config.clock_speed_hz = (int)config->clock_hz;
    device_config.mode = 0;
    device_config.spics_io_num = config->cs_gpio;
    /* 这里用 polling transmit，一次只排一个事务，逻辑更直观。 */
    device_config.queue_size = 1;

    ret = spi_bus_add_device(config->spi_host, &device_config, &s_spi_device);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device failed: %s", esp_err_to_name(ret));
        return ret;
    }

    return ESP_OK;
}

static esp_err_t st7735_tft_driver_run_init_sequence(void)
{
    esp_err_t ret = ESP_OK;
    const uint8_t frame_control[] = { 0x01U, 0x2CU, 0x2DU };
    const uint8_t frame_control_3[] = { 0x01U, 0x2CU, 0x2DU, 0x01U, 0x2CU, 0x2DU };
    const uint8_t inversion_control[] = { 0x07U };
    const uint8_t power_control_1[] = { 0xA2U, 0x02U, 0x84U };
    const uint8_t power_control_2[] = { 0xC5U };
    const uint8_t power_control_3[] = { 0x0AU, 0x00U };
    const uint8_t power_control_4[] = { 0x8AU, 0x2AU };
    const uint8_t power_control_5[] = { 0x8AU, 0xEEU };
    const uint8_t vcom_control[] = { 0x0EU };
    const uint8_t color_mode[] = { 0x05U };
    const uint8_t madctl[] = { s_tft_config.madctl };
    const uint8_t gamma_positive[] = {
        0x02U, 0x1CU, 0x07U, 0x12U, 0x37U, 0x32U, 0x29U, 0x2DU,
        0x29U, 0x25U, 0x2BU, 0x39U, 0x00U, 0x01U, 0x03U, 0x10U
    };
    const uint8_t gamma_negative[] = {
        0x03U, 0x1DU, 0x07U, 0x06U, 0x2EU, 0x2CU, 0x29U, 0x2DU,
        0x2EU, 0x2EU, 0x37U, 0x3FU, 0x00U, 0x00U, 0x02U, 0x10U
    };

    /*
     * 初始化序列来自 ST7735 常见 128x160 模块配置。
     * 如果屏幕颜色反了、方向不对，通常优先检查 MADCTL、COLMOD 和接线。
     */
    ret = st7735_tft_driver_write_command(ST7735_CMD_SWRESET);
    if (ret != ESP_OK) {
        return ret;
    }
    vTaskDelay(pdMS_TO_TICKS(150));

    ret = st7735_tft_driver_write_command(ST7735_CMD_SLPOUT);
    if (ret != ESP_OK) {
        return ret;
    }
    vTaskDelay(pdMS_TO_TICKS(120));

    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_FRMCTR1, frame_control, sizeof(frame_control)), TAG, "FRMCTR1 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_FRMCTR2, frame_control, sizeof(frame_control)), TAG, "FRMCTR2 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_FRMCTR3, frame_control_3, sizeof(frame_control_3)), TAG, "FRMCTR3 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_INVCTR, inversion_control, sizeof(inversion_control)), TAG, "INVCTR failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_PWCTR1, power_control_1, sizeof(power_control_1)), TAG, "PWCTR1 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_PWCTR2, power_control_2, sizeof(power_control_2)), TAG, "PWCTR2 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_PWCTR3, power_control_3, sizeof(power_control_3)), TAG, "PWCTR3 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_PWCTR4, power_control_4, sizeof(power_control_4)), TAG, "PWCTR4 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_PWCTR5, power_control_5, sizeof(power_control_5)), TAG, "PWCTR5 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_VMCTR1, vcom_control, sizeof(vcom_control)), TAG, "VMCTR1 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command(ST7735_CMD_INVOFF), TAG, "INVOFF failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_MADCTL, madctl, sizeof(madctl)), TAG, "MADCTL failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_COLMOD, color_mode, sizeof(color_mode)), TAG, "COLMOD failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_GMCTRP1, gamma_positive, sizeof(gamma_positive)), TAG, "GMCTRP1 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_GMCTRN1, gamma_negative, sizeof(gamma_negative)), TAG, "GMCTRN1 failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command(ST7735_CMD_NORON), TAG, "NORON failed");
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command(ST7735_CMD_DISPON), TAG, "DISPON failed");
    vTaskDelay(pdMS_TO_TICKS(120));

    return ESP_OK;
}

static esp_err_t st7735_tft_driver_set_address_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t column_data[4] = { 0 };
    uint8_t row_data[4] = { 0 };

    /*
     * address window 告诉屏幕“接下来写入的像素填到哪一块区域”。
     * 这里每次刷新整屏，所以窗口是 0,0 到 width-1,height-1。
     */
    x0 = (uint16_t)(x0 + s_tft_config.x_offset);
    x1 = (uint16_t)(x1 + s_tft_config.x_offset);
    y0 = (uint16_t)(y0 + s_tft_config.y_offset);
    y1 = (uint16_t)(y1 + s_tft_config.y_offset);

    column_data[0] = (uint8_t)(x0 >> 8);
    column_data[1] = (uint8_t)(x0 & 0xFFU);
    column_data[2] = (uint8_t)(x1 >> 8);
    column_data[3] = (uint8_t)(x1 & 0xFFU);
    row_data[0] = (uint8_t)(y0 >> 8);
    row_data[1] = (uint8_t)(y0 & 0xFFU);
    row_data[2] = (uint8_t)(y1 >> 8);
    row_data[3] = (uint8_t)(y1 & 0xFFU);

    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_CASET, column_data, sizeof(column_data)), TAG, "CASET failed");
    ESP_RETURN_ON_ERROR(st7735_tft_driver_write_command_data(ST7735_CMD_RASET, row_data, sizeof(row_data)), TAG, "RASET failed");
    return st7735_tft_driver_write_command(ST7735_CMD_RAMWR);
}

static void st7735_tft_driver_set_pixel(uint16_t x, uint16_t y, uint16_t color)
{
    uint32_t offset = 0U;

    if ((x >= s_tft_config.width) || (y >= s_tft_config.height)) {
        return;
    }

    /* RGB565 一个像素 2 字节，高字节先发给屏幕。 */
    offset = ((uint32_t)y * s_tft_config.width + x) * ST7735_BYTES_PER_PIXEL;
    s_framebuffer[offset] = (uint8_t)(color >> 8);
    s_framebuffer[offset + 1U] = (uint8_t)(color & 0xFFU);
}

static const uint8_t *st7735_tft_driver_get_glyph(char character)
{
    /*
     * 这里内置了一个很小的 5x7 ASCII 字库，只放显示界面会用到的字符。
     * 后续如果需要中文或更多字符，建议换成完整字体渲染方案。
     */
    static const uint8_t glyph_space[ST7735_GLYPH_WIDTH] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const uint8_t glyph_minus[ST7735_GLYPH_WIDTH] = { 0x08, 0x08, 0x08, 0x08, 0x08 };
    static const uint8_t glyph_dot[ST7735_GLYPH_WIDTH] = { 0x00, 0x00, 0x60, 0x60, 0x00 };
    static const uint8_t glyph_0[ST7735_GLYPH_WIDTH] = { 0x3E, 0x51, 0x49, 0x45, 0x3E };
    static const uint8_t glyph_1[ST7735_GLYPH_WIDTH] = { 0x00, 0x42, 0x7F, 0x40, 0x00 };
    static const uint8_t glyph_2[ST7735_GLYPH_WIDTH] = { 0x42, 0x61, 0x51, 0x49, 0x46 };
    static const uint8_t glyph_3[ST7735_GLYPH_WIDTH] = { 0x21, 0x41, 0x45, 0x4B, 0x31 };
    static const uint8_t glyph_4[ST7735_GLYPH_WIDTH] = { 0x18, 0x14, 0x12, 0x7F, 0x10 };
    static const uint8_t glyph_5[ST7735_GLYPH_WIDTH] = { 0x27, 0x45, 0x45, 0x45, 0x39 };
    static const uint8_t glyph_6[ST7735_GLYPH_WIDTH] = { 0x3C, 0x4A, 0x49, 0x49, 0x30 };
    static const uint8_t glyph_7[ST7735_GLYPH_WIDTH] = { 0x01, 0x71, 0x09, 0x05, 0x03 };
    static const uint8_t glyph_8[ST7735_GLYPH_WIDTH] = { 0x36, 0x49, 0x49, 0x49, 0x36 };
    static const uint8_t glyph_9[ST7735_GLYPH_WIDTH] = { 0x06, 0x49, 0x49, 0x29, 0x1E };
    static const uint8_t glyph_A[ST7735_GLYPH_WIDTH] = { 0x7E, 0x11, 0x11, 0x11, 0x7E };
    static const uint8_t glyph_B[ST7735_GLYPH_WIDTH] = { 0x7F, 0x49, 0x49, 0x49, 0x36 };
    static const uint8_t glyph_C[ST7735_GLYPH_WIDTH] = { 0x3E, 0x41, 0x41, 0x41, 0x22 };
    static const uint8_t glyph_I[ST7735_GLYPH_WIDTH] = { 0x00, 0x41, 0x7F, 0x41, 0x00 };
    static const uint8_t glyph_N[ST7735_GLYPH_WIDTH] = { 0x7F, 0x02, 0x0C, 0x10, 0x7F };
    static const uint8_t glyph_P[ST7735_GLYPH_WIDTH] = { 0x7F, 0x09, 0x09, 0x09, 0x06 };
    static const uint8_t glyph_R[ST7735_GLYPH_WIDTH] = { 0x7F, 0x09, 0x19, 0x29, 0x46 };
    static const uint8_t glyph_S[ST7735_GLYPH_WIDTH] = { 0x26, 0x49, 0x49, 0x49, 0x32 };
    static const uint8_t glyph_T[ST7735_GLYPH_WIDTH] = { 0x01, 0x01, 0x7F, 0x01, 0x01 };
    static const uint8_t glyph_W[ST7735_GLYPH_WIDTH] = { 0x7F, 0x20, 0x18, 0x20, 0x7F };
    static const uint8_t glyph_Y[ST7735_GLYPH_WIDTH] = { 0x03, 0x04, 0x78, 0x04, 0x03 };

    switch (character) {
        case 'A':
            return glyph_A;
        case 'B':
            return glyph_B;
        case 'C':
            return glyph_C;
        case 'I':
            return glyph_I;
        case '-':
            return glyph_minus;
        case 'N':
            return glyph_N;
        case '.':
            return glyph_dot;
        case '0':
            return glyph_0;
        case '1':
            return glyph_1;
        case '2':
            return glyph_2;
        case '3':
            return glyph_3;
        case '4':
            return glyph_4;
        case '5':
            return glyph_5;
        case '6':
            return glyph_6;
        case '7':
            return glyph_7;
        case '8':
            return glyph_8;
        case '9':
            return glyph_9;
        case 'P':
            return glyph_P;
        case 'R':
            return glyph_R;
        case 'S':
            return glyph_S;
        case 'T':
            return glyph_T;
        case 'W':
            return glyph_W;
        case 'Y':
            return glyph_Y;
        case ' ':
        default:
            return glyph_space;
    }
}

static esp_err_t st7735_tft_driver_draw_char(uint16_t x, uint16_t y, char character)
{
    const uint8_t *glyph = NULL;
    uint8_t column = 0U;
    uint8_t row = 0U;

    if ((x + ST7735_CHAR_WIDTH) > s_tft_config.width) {
        return ESP_ERR_INVALID_ARG;
    }
    if ((y + ST7735_CHAR_HEIGHT) > s_tft_config.height) {
        return ESP_ERR_INVALID_ARG;
    }

    glyph = st7735_tft_driver_get_glyph(character);
    for (column = 0U; column < ST7735_GLYPH_WIDTH; column++) {
        for (row = 0U; row < ST7735_GLYPH_HEIGHT; row++) {
            /* 字库里每一位代表一个像素点，放大后写入 framebuffer。 */
            if ((glyph[column] & (1U << row)) != 0U) {
                uint8_t scale_x = 0U;
                uint8_t scale_y = 0U;

                for (scale_x = 0U; scale_x < ST7735_CHAR_SCALE; scale_x++) {
                    for (scale_y = 0U; scale_y < ST7735_CHAR_SCALE; scale_y++) {
                        st7735_tft_driver_set_pixel(
                            (uint16_t)(x + (column * ST7735_CHAR_SCALE) + scale_x),
                            (uint16_t)(y + (row * ST7735_CHAR_SCALE) + scale_y),
                            ST7735_COLOR_WHITE);
                    }
                }
            }
        }
    }

    return ESP_OK;
}

esp_err_t st7735_tft_driver_init(const st7735_tft_driver_config_t *config)
{
    esp_err_t ret = ESP_OK;

    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if ((config->width != ST7735_WIDTH) ||
        (config->height != ST7735_HEIGHT) ||
        (config->clock_hz == 0U) ||
        !st7735_tft_driver_is_gpio_valid(config->sclk_gpio) ||
        !st7735_tft_driver_is_gpio_valid(config->mosi_gpio) ||
        !st7735_tft_driver_is_gpio_valid(config->cs_gpio) ||
        !st7735_tft_driver_is_gpio_valid(config->dc_gpio)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_is_initialized) {
        ESP_LOGW(TAG, "st7735 tft driver already initialized");
        return ESP_OK;
    }

    s_tft_config = *config;
    memset(s_framebuffer, 0, sizeof(s_framebuffer));

    /* 先配置普通 GPIO，再初始化 SPI，最后跑屏幕控制器初始化序列。 */
    ret = st7735_tft_driver_configure_gpio(config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config failed: %s", esp_err_to_name(ret));
        return ret;
    }

    if (st7735_tft_driver_is_gpio_valid(config->bl_gpio)) {
        /* 初始化过程中先关背光，避免用户看到随机显存或闪屏。 */
        ESP_ERROR_CHECK(gpio_set_level(config->bl_gpio, config->backlight_active_level == 0U ? 1 : 0));
    }

    ret = st7735_tft_driver_init_spi(config);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = st7735_tft_driver_reset(config);
    if (ret != ESP_OK) {
        return ret;
    }

    ret = st7735_tft_driver_run_init_sequence();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "st7735 init sequence failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_is_initialized = true;

    ret = st7735_tft_driver_refresh();
    if (ret != ESP_OK) {
        return ret;
    }

    if (st7735_tft_driver_is_gpio_valid(config->bl_gpio)) {
        /* 首帧黑屏刷新完成后再开背光，观感更干净。 */
        ESP_ERROR_CHECK(gpio_set_level(config->bl_gpio, config->backlight_active_level == 0U ? 0 : 1));
    }

    ESP_LOGI(
        TAG,
        "st7735 tft initialized, host=%d, sclk=%d, mosi=%d, cs=%d, dc=%d, rst=%d, bl=%d",
        (int)config->spi_host,
        (int)config->sclk_gpio,
        (int)config->mosi_gpio,
        (int)config->cs_gpio,
        (int)config->dc_gpio,
        (int)config->rst_gpio,
        (int)config->bl_gpio);
    return ESP_OK;
}

esp_err_t st7735_tft_driver_clear(void)
{
    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 这里只清内存，调用者可以一次画多行，最后统一 refresh，减少 SPI 刷新次数。 */
    memset(s_framebuffer, 0, sizeof(s_framebuffer));
    return ESP_OK;
}

esp_err_t st7735_tft_driver_draw_string(uint16_t x, uint8_t page, const char *text)
{
    uint16_t cursor_x = x;
    uint16_t y = (uint16_t)(page * ST7735_CHAR_HEIGHT);

    if (text == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /* page 是文本行号，每行高度固定 16 像素，适合简单状态页。 */
    while ((*text != '\0') && ((cursor_x + ST7735_CHAR_WIDTH) <= s_tft_config.width)) {
        esp_err_t ret = st7735_tft_driver_draw_char(cursor_x, y, *text);
        if (ret != ESP_OK) {
            return ret;
        }

        cursor_x = (uint16_t)(cursor_x + ST7735_CHAR_WIDTH);
        text++;
    }

    return ESP_OK;
}

esp_err_t st7735_tft_driver_refresh(void)
{
    if (!s_is_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    /* 刷新整屏：先设置写入窗口，再把 framebuffer 一口气发送出去。 */
    ESP_RETURN_ON_ERROR(
        st7735_tft_driver_set_address_window(
            0U,
            0U,
            (uint16_t)(s_tft_config.width - 1U),
            (uint16_t)(s_tft_config.height - 1U)),
        TAG,
        "set address window failed");

    return st7735_tft_driver_write_data(s_framebuffer, ST7735_BUFFER_SIZE);
}
