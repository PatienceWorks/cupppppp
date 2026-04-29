# JY61P Portability Notes

## Goal

This project now splits the JY61P support into:

- `jy61p_protocol`
- `jy61p_port_esp32`
- `jy61p_driver`

That layout keeps the current ESP32-S3 project easy to use while making the protocol logic reusable on other MCUs.

## File Roles

- `components/drivers/include/jy61p_protocol.h`
  Pure protocol definitions, parser state, parsed data structure, and command builders.
- `components/drivers/jy61p_protocol.c`
  Frame assembly, checksum verification, acceleration/gyro/angle parsing, and register-response parsing.
- `components/drivers/jy61p_port_esp32.h`
  ESP32 UART/time abstraction used by the current project.
- `components/drivers/jy61p_port_esp32.c`
  ESP-IDF specific implementation based on `uart_*`, `esp_timer_get_time()`, and FreeRTOS delay.
- `components/drivers/include/jy61p_driver.h`
  Project-facing driver API. Service layer keeps using this file.
- `components/drivers/jy61p_driver.c`
  Thin wrapper that combines protocol layer and ESP32 port layer.

## If You Port To Another MCU

Keep these files:

- `components/drivers/include/jy61p_protocol.h`
- `components/drivers/jy61p_protocol.c`

Replace these files:

- `components/drivers/jy61p_port_esp32.h`
- `components/drivers/jy61p_port_esp32.c`

You will need equivalent platform functions for:

- UART read
- UART write
- UART baud-rate switch
- UART RX flush
- microsecond timestamp
- millisecond delay

## Suggested Porting Workflow

1. Copy `jy61p_protocol.h/.c` into the new project.
2. Write a new port layer such as `jy61p_port_stm32.c`.
3. Reuse the current `jy61p_driver.c` structure, but swap the ESP32 port include for the new platform port include.
4. Keep upper-layer logic such as startup zeroing and OLED display in the service layer, not in the protocol layer.

## Why This Split Helps

- Protocol parsing can be tested independently from the MCU.
- Changing UART drivers no longer risks breaking frame parsing logic.
- Future ports only need to adapt platform IO and time functions.
