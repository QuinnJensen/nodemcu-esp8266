# sensors_esp32c3

ESP32-C3 SuperMini (built-in 0.42" 72×40 OLED) port of [`sketches/sensors`](../sensors).
Reads a DS18B20 1-Wire temperature bus (or optional simulated sensors), publishes MQTT
telemetry, and serves the shared Web UI, OTA `/update`, and Prometheus `/metrics`.

## Build & Deploy

```sh
# Build firmware from monorepo root
pio run -e sensors_esp32c3

# Flash firmware via USB
pio run -e sensors_esp32c3 -t upload

# Flash LittleFS web UI (run with -d so PlatformIO uses data_dir = ../sensors/data)
pio run -d sketches/sensors_esp32c3 -t uploadfs

# Routed subnet HTTP OTA (requires min_spiffs.csv on flash; flash once via USB if upgrading from default.csv)
curl -F "firmware=@.pio/build/sensors_esp32c3/firmware.bin" http://<ip>/update
curl -F "filesystem=@.pio/build/sensors_esp32c3/littlefs.bin" http://<ip>/update
```

> **Note:** Uses `ESPAsyncWebServer` + `AsyncTCP` on `ESP32-C3` (`min_spiffs.csv`, 128 KB LittleFS); serving `index.html.gz` (~15.5 KB) keeps LittleFS well within 128 KB and speeds up web UI loads on weak Wi-Fi.

## Pin Assignments

| GPIO | Function |
|------|----------|
| `GPIO 2` | 1-Wire bus (DS18B20, requires 4.7 kΩ pull-up to `3V`) |
| `GPIO 5` | I2C SDA (built-in 0.42" SSD1306 OLED, `0x3C`) |
| `GPIO 6` | I2C SCL (built-in 0.42" SSD1306 OLED, `0x3C`) |
| `GPIO 8` | Onboard blue LED (active LOW) |
| `GPIO 9` | `BOOT` button (hold on startup to force Wi-Fi/MQTT portal) |

## 72×40 OLED Layout (`U8g2`, `u8g2_font_5x8_tf`)

- **Line 1 (`y=8`):** Device ID (up to 13 chars) + activity dot
- **Line 2 (`y=18`):** Sensor 1 (`<name≤7> <temp>F`), or `no sensors` / `Sensors off`
- **Line 3 (`y=28`):** Sensor 2 (`<name≤7> <temp>F`), or `MQTT: up` / `MQTT: down` when 0 sensors
- **Line 4 (`y=39`):** Transient status message or local IP address
