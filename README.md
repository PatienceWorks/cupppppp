# cupppppp

ESP32-S3 smart cup holder project with posture control, MAX30102 heart-rate sensing,
ST7735 128x160 SPI TFT display, and JY61P posture sensor support.

## Build

Use the bundled helper script from the project root:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\idf_task.ps1 build
```

## Main Modules

- `components/drivers`: low-level device drivers.
- `components/service`: posture, heart-rate, and display services.
- `components/bsp`: board pin and hardware configuration.
- `main`: application entry point.
- `docs/modules`: module notes and wiring references.
