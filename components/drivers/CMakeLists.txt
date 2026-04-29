idf_component_register(
    SRCS "servo_driver.c" "jy61p_driver.c" "jy61p_protocol.c" "jy61p_port_esp32.c" "ssd1306_oled_driver.c" "max30102_driver.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer
)
