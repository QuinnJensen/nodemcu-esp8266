# Project System State - Firmware Mission Control

This file maintains the active grounding and build state for the **Firmware Mission Control** repository.

## 1. System Environment
*   **Operating System:** Linux
*   **Active Workspace:** `/home/joe-mcu/m/nodemcu-esp8266`
*   **PlatformIO Core:** Version 6.2.0
*   **PlatformIO Executable:** `~/.local/bin/pio` (installed in `~/.platformio/penv`, symlinked to PATH)
*   **Python Version:** Python 3.12.3

## 2. Project Architecture & Configurations
The project contains a modular shared library under `lib/shared` and four firmware sketches in the `sketches` directory:
1.  **sensors** (`sketches/sensors`): DS18B20 temperature scanning, water analog probe sampling, and MQTT telemetry publishing (ESP8266).
2.  **sensors_esp32c3** (`sketches/sensors_esp32c3`): ESP32-C3 SuperMini 0.42" OLED port of `sensors` (DS18B20 1-Wire, MQTT, Web UI, Prometheus `/metrics`, HTTP/ArduinoOTA, 72×40 `U8g2` display).
3.  **water_heater** (`sketches/water_heater`): High-priority water heating control featuring async MQTT communication.
4.  **uhf_modulator** (`sketches/uhf_modulator`): Jitter-free high-frequency SSR controller with a 120Hz Timer1 ISR and Bresenham scheduling.

## 3. Migration Actions Completed
*   **Instruction File Migration:** Renamed the legacy `GEMINI.md` to `ANTIGRAVITY.md` as part of migrating the codebase context to the Antigravity assistant.
*   **Portability Fixes:** Modified the root `platformio.ini` to replace hardcoded, absolute user directory paths (`/home/qcjensen/nodemcu-esp8266/...`) with portable, relative paths (`sketches/sensors/data`, etc.).
*   **Build Validation:** Successfully validated full compilation of all three environments using PlatformIO:
    *   `sensors`: Built successfully.
    *   `water_heater`: Built successfully.
    *   `uhf_modulator`: Built successfully.
*   **Feature Switches Implementation & Zero-Probing Gating:** Added two runtime feature switches (`waterProbeEnabled` and `sensorNetworkEnabled`) with:
    *   Unified configuration options in `AppConfig` and endpoints (`/api/config/features`).
    *   **Strict Zero-Probing:** Gated `scanSensors()`, `requestTemperatureConversion()`, `readTemperatures()`, and `collectTemperatureResults()` in `lib/shared/sensor_bus.cpp` to halt physical 1-Wire bus activity when `sensorNetworkEnabled == false`. Gated `beginWaterSample()` and `updateWaterSample()` to halt ADC polling when `waterProbeEnabled == false`.
    *   **Heartbeat & Status Omission:** Device MQTT status heartbeats (`publishAggregateStatus`, `publishHeaterStatus`, `publishUhfStatus`) and `/api/status` payloads completely omit disabled fields (`sensorcount`, `simulated`, `networkdetected`, and `sensors` array when sensors are disabled; `water` object when water probe is disabled).
    *   **Endpoint Protection:** `/api/temps` and `/api/water` return `{"enabled": false}` when disabled. Manual trigger endpoints (`/api/sensors/scan`, `/api/water/sample`) reject requests with HTTP 400 when disabled.
    *   Web UIs: Greyed-out cards, clean disabled page states, and hotlinks to settings in the Web UIs.
    *   Command validation and error publishing over MQTT for disabled features.
    *   Prometheus metrics exclusion (lobotomization) when disabled.
    *   On-board OLED display integration (printing "- disabled -", "Sensors off", or "Sensors disabled" fallbacks on the status display screens when the relevant features are switched off).
*   **Water Level Probe v3 Upgrade:** Rewrote the analog level-detection code to support the simplified hardware schematic (`new water probe v3.jpg`):
    *   Removed legacy GPIO `PROBE_EN` / `D0` toggle control logic (`D0` is now unused).
    *   Implemented synchronous 3-conversion ADC averages on the `A0` input.
    *   Simplified sampling to run on a clean 15-second loop inside `updateWaterSample()`.
    *   Preserved existing threshold array mapping and classification bounds.
*   **1-Wire Failure Analysis & Field Diagnostics:** Investigated erratic temperature reporting on sensor `28E1242500000016` and authored [`DS18B20-FAILURE-ANALYSIS.md`](DS18B20-FAILURE-ANALYSIS.md) documenting counterfeit clone silicon fingerprints (serial numbers containing `00 00 00`), capacitive register degradation, and moisture ingress in waterproof stainless capsules.
*   **Deployment & OTA Best Practices:**
    *   **Filesystem Synchronization:** Verify and update LittleFS (`uploadfs` or `/update`) whenever firmware or web assets (`data/index.html`) are updated to ensure UI controls match firmware capabilities.
    *   **Routed Network OTA Flashing:** When flashing devices across routed subnets where ArduinoOTA (port 8266) times out, use the HTTP update server:
        *   Firmware: `curl -F "firmware=@.pio/build/<env>/firmware.bin" http://<ip>/update`
        *   Filesystem: `curl -F "filesystem=@.pio/build/<env>/littlefs.bin" http://<ip>/update`
*   **1-Wire Driver Vendoring, Calibration & Diagnostics:**
    *   Vendored `OneWire` (`2.3.8`) into `lib/OneWire` with ESP8266 `IRAM_ATTR`, `10–200 µs` presence-window polling, 3-sample majority voting in `read_bit()`, and `measureBusRiseTimeUs()` / `drivenLow` / search-failure diagnostics.
    *   Added persistent LittleFS bus calibration (`/onewire_cal.json`) in `lib/shared/sensor_bus.cpp` that measures rise time and presence timing on boot, adjusts `readSampleDelayUs`, and logs `[1W-CAL]` changes.
    *   Added boot-time `D2` (`GPIO4`) register/mode self-checks (`[1W-GPIO]`, including `D1`/`D7` comparison) and 3-pass `scanSensors()` diagnostics (`[1W-SCAN]`).
*   **Switchable Simulated Sensors:** Synthetic fallback sensors (`sensor1..3`) are gated behind `simulated_sensors_enabled` (default `false`) in `AppConfig` and toggled via `/api/config/features` / Settings UI. When `false` (default) and no physical sensors are present, `sensorcount` is `0` and `simulated` is `false` so real-time dashboards are not polluted with noise.
*   **MQTT Publish Stack Hardening:** Heap-allocated the `mqttbuffersize` buffer in `publishJsonDocToTopic()` (`lib/shared/mqtt_client.cpp`).
*   **ESP32-C3 SuperMini 0.42" OLED Port (`sensors_esp32c3`):**
    *   Added `lib/shared/platform_compat.h` and `#ifdef ESP32` / `#ifdef DISPLAY_72X40` support across `lib/shared` (`app_state`, `display_ui`, `metrics_server`, `mqtt_client`, `ota_update`, `sensor_bus`, `web_ui`, `wifi_portal`) and `lib/OneWire/OneWire.cpp` (ESP32 critical-section scoping in `reset()` and `measureBusRiseTimeUs()`), preserving all ESP8266 builds.
    *   Created `sketches/sensors_esp32c3/` sharing `data/`, `scripts/`, `mqtt_commands.*`, `mqtt_publish.*`, and `scheduler.*` via symlinks, using `U8g2` (`U8G2_SSD1306_72X40_ER_F_HW_I2C` on `SDA=5`, `SCL=6`), `min_spiffs.csv` partitions, and USB CDC serial.
    *   Backed up factory firmware (`firmware_backup_esp32c3_146393761E74.bin`), flashed firmware and LittleFS, and verified live Wi-Fi/MQTT/Web UI operation at `192.168.0.166`.
*   **ESP32-C3 Async Web UI, Single-Sourced `WebReq` Abstraction & WDT Fix (`074e6be`):**
    *   Fixed 15 s `esp_task_wdt` resets on ESP32-C3 caused by 2-arg `wifiClient.connect(ip, port)` ignoring `setTimeout(1500)` in `lib/shared/mqtt_client.cpp` (switched to 3-arg `connect(sResolvedIp, config.mqttPort, 1500)`).
    *   Migrated ESP32 (`#ifdef ESP32`) to `ESPAsyncWebServer` + `AsyncTCP` with stream/heap throttling (`kMaxStreams = 2`, `kMinStreamHeap = 32768`) and async `/update` OTA, while keeping ESP8266 on `ESP8266WebServer` + `ESP8266HTTPUpdateServer` after verifying on `mbr` (`192.168.0.149`) that `ESPAsyncWebServer` reduces ESP8266 free heap from `~15.2 KB` to `~11.5 KB` (breaking `/api/console/log` and `/update`).
    *   Added `WebReq` / `WebMethod` / `webOn()` / `webHasArg()` / `webArg()` / `webSend*()` in `lib/shared/web_ui.h` so all 4 sketch UIs stay single-sourced with zero `#ifdef`s, plus deferred config/scan execution in `serviceDeferredWebActions()` and `.gz` LittleFS serving (`index.html.gz`, `15,497` B).

## 4. Environment-Specific Commands
To run PlatformIO commands from the project root directory:
*   Build sensors: `pio run -e sensors`
*   Build sensors (ESP32-C3): `pio run -e sensors_esp32c3`
*   Upload ESP32-C3 LittleFS: `pio run -d sketches/sensors_esp32c3 -t uploadfs`
*   Build heater: `pio run -e water_heater`
*   Build UHF modulator: `pio run -e uhf_modulator`
*   Build LittleFS image: `cd sketches/<sketch> && pio run -t buildfs`
*   OTA deploy via HTTP: `curl -F "firmware=@.pio/build/<env>/firmware.bin" http://<ip>/update`
