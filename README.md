# ESP32-C3 MAX7219 LED Matrix Clock

Clock and weather display using ESP32-C3 + MAX7219 LED matrix modules, based on [ESPTimeCast](https://github.com/mfactory-osaka/ESPTimeCast).

## Hardware

- **Board:** ESP32-C3 SuperMini (or compatible)
- **Display:** 4x MAX7219 8x32 LED Matrix modules (DIP-16, FC16 type)
- **Power:** USB-C or 5V external supply (2A recommended)

## Wiring

| ESP32-C3 Pin | MAX7219 Input | Description |
|:---:|:---:|:---|
| GPIO4 | CLK | Clock |
| GPIO10 | CS | Chip Select |
| GPIO6 | DIN | Data In |
| 5V | VCC | Power |
| GND | GND | Ground |

Connect MAX7219 modules in cascade (DOUT of one module to DIN of next):

| Module 1 DOUT | Module 2 DIN |
|:---:|:---:|
| Module 2 DOUT | Module 3 DIN |
| Module 3 DOUT | Module 4 DIN |

All CS pins connected together to GPIO10. All CLK/DIN/GND shared.

## Installation (PlatformIO)

```bash
# Install PlatformIO Core/IDE if not already installed
pip install platformio

# Clone and build
cd esp32-c3-max7219
pio run
pio run --target upload
pio run --monitor-speed 115200
```

## First Setup

1. Flash the firmware via USB
2. If WiFi credentials are not saved, device creates AP:
   - **SSID:** `ESP32-MatrixClock`
   - **Password:** `12345678`
3. Connect to the AP and open `http://192.168.4.1` in a browser
4. Configure WiFi, weather API key (OpenWeatherMap), and display settings
5. Save — device restarts and connects to your WiFi

## Features

- NTP time sync with automatic timezone support
- Live weather from OpenWeatherMap
- Configurable 12/24h clock format
- Date display toggle
- Auto dimming (schedule or sunrise/sunset)
- Web configuration interface
- Brightness control (0-15)
- Display flip for mounting orientation

## Libraries Required

- MD_Parola by majicDesigns
- MD_MAX72XX by majicDesigns  
- ESPAsyncWebServer by ESP32Async
- ArduinoJson by Benoit Blanchon

All installed automatically via PlatformIO lib_deps.
