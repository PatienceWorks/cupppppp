idf_component_register(
    SRCS "st7735_tft_driver.c" "servo_driver.c" "jy61p_driver.c" "jy61p_protocol.c" "jy61p_port_esp32.c" "max30102_driver.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer
)
