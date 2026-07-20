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

## Installation (Arduino IDE)

### 1. Установите плату ESP32 в Arduino IDE

- Откройте **File -> Preferences**
- В поле **Additional Board Manager URLs** добавьте:
  ```
  https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
  ```
- Откройте **Tools -> Board -> Board Manager**, найдите `ESP32` и установите пакет **ESP32 by Espressif Systems**

### 2. Установите необходимые библиотеки

Откройте **Sketch -> Include Library -> Manage Libraries...** и установите:

| Библиотека | Версия |
|---|---|
| MD_Parola | ^3.6.4 |
| MD_MAX72XX | ^3.2.0 |
| ESP Async WebServer | ^3.9.0 |
| ArduinoJson | ^7.2.0 |

### 3. Загрузите скетч

1. Откройте файл `main.ino` в Arduino IDE
2. Выберите плату: **Tools -> Board -> ESP32 Arduino -> ESP32-C3 Dev Module**
3. Настройте параметры (Tools):
   - **Flash Size:** 4MB (or auto)
   - **USB CDC On Boot:** Enabled (для отладки по Serial)
   - **Upload Speed:** 921600
4. Нажмите кнопку **Upload**

> **Примечание о памяти:** Скетч использует ~3MB flash-памяти. Если нужна SPIFFS для хранения файлов, измените раздел (Partition Scheme) на **4M (3MB App)** в **Tools -> Partition Scheme**.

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

Установить через **Sketch -> Include Library -> Manage Libraries...**:

| Библиотека | Автор |
|---|---|
| MD_Parola | majicDesigns |
| MD_MAX72XX | majicDesigns |
| ESP Async WebServer | ESP32Async |
| ArduinoJson | Benoit Blanchon |
