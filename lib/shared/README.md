# esp8266-common

Shared PlatformIO library for NodeMCU (ESP8266) and ESP32-C3 sketches in this monorepo.

## Modules

| Module | Description |
|---|---|
| `app_config` | LittleFS-persisted MQTT/device configuration. Manages runtime feature switches (`sensor_network_enabled`, `water_probe_enabled`, `simulated_sensors_enabled`). Sketches can add/load extra fields via `setAppConfigExtraHooks()`. |
| `app_state` | Runtime state variables. 1-Wire / water-probe sections are compile-time gated by `SHARED_LIB_USE_ONEWIRE` / `SHARED_LIB_USE_WATER_PROBE`. |
| `wifi_portal` | WiFiManager captive portal + reconnect logic. Display callbacks are sketch-supplied via `setWifiPortalDisplayCallbacks()`. |
| `mqtt_client` | PubSubClient wrapper with a non-blocking reconnect state machine (using 3-arg `connect(ip, port, 1500)` on ESP32 so SYN timeouts don't trip `esp_task_wdt`). Publish + subscribe helpers. |
| `metrics_server` | Prometheus `/metrics` HTTP endpoint (`ESPAsyncWebServer` on ESP32, `ESP8266WebServer` on ESP8266). Sketches register `setMetricsExtra()` to append device-specific metrics and `setMetricsNamePrefix()` to namespace them. Suppresses metrics for disabled features. |
| `display_ui` | SSD1306 OLED status rendering and animated spinner. Sketches register `setDisplayBodyRenderer()` to draw their middle-of-screen content. Handles disabled feature display text. |
| `web_ui` | Web UI plumbing (status/config/console/fs endpoints, `/api/config/features`, `.gz` static file fallback). Uses `ESPAsyncWebServer` with heap/stream throttling on ESP32 and `ESP8266WebServer` on ESP8266, exposing `WebReq`/`webOn()`/`webSend*()` so sketch routes stay single-sourced. |
| `console_log` | Ring-buffer text console (32 entries × 256 chars) consumed by the browser via `/api/console/log?after=<seq>`. |
| `sensor_bus` | DS18B20 1-Wire bus scan + temperature reading using vendored `lib/OneWire` (compile in with `SHARED_LIB_USE_ONEWIRE`). Includes persistent `/onewire_cal.json` boot timing calibration, `[1W-GPIO]` / `[1W-SCAN]` diagnostics, halts all bus activity when `sensor_network_enabled` is false, and optionally falls back to 3 simulated sensors (`sensor1..3`) when `simulated_sensors_enabled` is true. |
| `sensor_names` | Persistent address→name mapping in `/sensor_names.json`. Compile in with `SHARED_LIB_USE_ONEWIRE`. |
| `util` | IP-to-string, timestamp, topic sanitizer helpers, NTP setup. |

## Sketches that use this library

- **sensors** (`sketches/sensors/`) — DS18B20 temperatures + water probe + Prometheus (ESP8266)
- **sensors_esp32c3** (`sketches/sensors_esp32c3/`) — DS18B20 temperatures + 72×40 `U8g2` OLED + Prometheus (ESP32-C3)
- **water_heater** (`sketches/water_heater/`) — SSR power controller + optional DS18B20
- **uhf_modulator** (`sketches/uhf_modulator/`) — 433 MHz OOK transmitter + optional DS18B20

## Compile-time flags

| Flag | Effect |
|---|---|
| `SHARED_LIB_USE_ONEWIRE` | Compile in DS18B20 1-Wire driver, sensor_names, and related state |
| `SHARED_LIB_USE_WATER_PROBE` | Compile in `waterTopic`, `waterAdcRaw` and friends |
| `SHARED_LIB_DEFAULT_DEVICE_ID` | Default device ID string |
| `SHARED_LIB_DEFAULT_BASE_TOPIC` | Default MQTT base topic |
