// sensors_ui.cpp - ESP32-C3 0.42" OLED (72x40) hooks for shared display/metrics/web modules
#include <math.h>
#include "platform_compat.h"
#include "app_state.h"
#include "app_config.h"
#include "display_ui.h"
#include "metrics_server.h"
#include "web_ui.h"
#include "console_log.h"
#include "sensor_bus.h"
#include "sensor_names.h"
#include "util.h"
#include "mqtt_publish.h"

// ── Display body: 2 compact lines (y=18, y=28) on 72x40 OLED ────────────────
static void sensorsDisplayBody() {
  u8g2.setFont(u8g2_font_5x8_tf);

  if (!config.sensorNetworkEnabled) {
    u8g2.drawStr(0, 18, "Sensors off");
    u8g2.drawStr(0, 28, mqtt.connected() ? "MQTT: up" : "MQTT: down");
    return;
  }

  if (sensorCount == 0) {
    u8g2.drawStr(0, 18, "no sensors");
    u8g2.drawStr(0, 28, mqtt.connected() ? "MQTT: up" : "MQTT: down");
    return;
  }

  for (uint8_t row = 0; row < 2; row++) {
    if (sensorCount <= 2 && row >= sensorCount) break;
    uint8_t idx = (displayStartSensor + row) % sensorCount;
    uint8_t y = (row == 0) ? 18 : 28;

    String label = sensorNames[idx][0] ? String(sensorNames[idx]) : String("S") + String(idx + 1);
    if (label.length() > 7) label = label.substring(0, 7);

    String val = isnan(sensorTempsC[idx])
      ? String("disc")
      : String(sensorTempsC[idx] * 9.0f / 5.0f + 32.0f, 1) + "F";

    String line = label + " " + val;
    if (line.length() > 14) line = line.substring(0, 14);
    u8g2.drawStr(0, y, line.c_str());
  }
}

// ── Metrics extras ─────────────────────────────────────────────────────────
static void sensorsMetricsExtra(String& m) {
  String idLabel = prometheusEscaped(safeDeviceId());
  if (config.sensorNetworkEnabled) {
    m += "# HELP temp_sensor_count Number of active sensors.\n";
    m += "# TYPE temp_sensor_count gauge\n";
    m += "temp_sensor_count{id=\"" + idLabel + "\"} " + String(sensorCount) + "\n";
    m += "# HELP temp_sensor_network_detected Real sensor network detected.\n";
    m += "# TYPE temp_sensor_network_detected gauge\n";
    m += String("temp_sensor_network_detected{id=\"") + idLabel + "\"} " + (sensorNetworkDetected ? "1\n" : "0\n");
    m += "# HELP temp_sensor_simulated Simulated sensors active.\n";
    m += "# TYPE temp_sensor_simulated gauge\n";
    m += String("temp_sensor_simulated{id=\"") + idLabel + "\"} " + (useFakeSensors ? "1\n" : "0\n");
    m += "# HELP temp_last_sensor_sample_seconds Seconds since last sensor sample.\n";
    m += "# TYPE temp_last_sensor_sample_seconds gauge\n";
    m += "temp_last_sensor_sample_seconds{id=\"" + idLabel + "\"} " + String((millis() - lastSensorSampleMs) / 1000UL) + "\n";

    for (uint8_t i = 0; i < sensorCount; i++) {
      String labels = "id=\"" + idLabel + "\"";
      labels += ",index=\"" + String(i + 1) + "\"";
      labels += ",address=\"" + prometheusEscaped(sensorAddressString(i)) + "\"";
      labels += ",name=\"" + prometheusEscaped(String(sensorNames[i])) + "\"";
      m += "temp_sensor_connected{" + labels + "} " + String(sensorPresent[i] ? 1 : 0) + "\n";
      if (!isnan(sensorTempsC[i])) {
        m += "temp_sensor_temp_c{" + labels + "} " + String(sensorTempsC[i], 4) + "\n";
        m += "temp_sensor_temp_f{" + labels + "} " + String(sensorTempsC[i] * 9.0f / 5.0f + 32.0f, 4) + "\n";
      }
    }
  }
}

// ── Web /api/status extras ─────────────────────────────────────────────────
static void sensorsStatusJson(JsonDocument& doc) {
  if (config.sensorNetworkEnabled) {
    doc["sensorcount"]     = sensorCount;
    doc["simulated"]       = useFakeSensors;
    doc["networkdetected"] = sensorNetworkDetected;
  }
}

static void sensorsConfigJson(JsonDocument& doc) {
  (void)doc;
}

// ── /help additions ────────────────────────────────────────────────────────
static bool sensorsHelp() {
  consoleLog(CLOG_INFO, "Shorthand commands (run via the MQTT command handler):");
  consoleLog(CLOG_INFO, "  scan        \xe2\x80\x94 scan bus + publish all sensor data");
  consoleLog(CLOG_INFO, "  status      \xe2\x80\x94 alias for scan");
  consoleLog(CLOG_INFO, "  heartbeat   \xe2\x80\x94 alias for scan");
  return true;
}

// ── Sensor-specific routes ─────────────────────────────────────────────────
static void handleApiTemps(WebReq req) {
  DynamicJsonDocument doc(2048);
  if (!config.sensorNetworkEnabled) {
    doc["enabled"]         = false;
    doc["sensorcount"]     = 0;
    doc["networkdetected"] = false;
    doc["simulated"]       = false;
    doc.createNestedArray("sensors");
    webSendJsonDoc(req, doc);
    return;
  }
  doc["sensorcount"]        = sensorCount;
  doc["simulated"]          = useFakeSensors;
  doc["networkdetected"]    = sensorNetworkDetected;
  doc["last_sample_ms_age"] = lastSensorSampleMs > 0 ? (millis() - lastSensorSampleMs) : 0;
  doc["last_rescan_ms_age"] = lastSensorRescanMs > 0 ? (millis() - lastSensorRescanMs) : 0;
  JsonArray sensors = doc.createNestedArray("sensors");
  for (uint8_t i = 0; i < sensorCount; i++) {
    JsonObject s = sensors.createNestedObject();
    s["index"]     = i + 1;
    s["name"]      = sensorNames[i];
    s["address"]   = sensorAddressString(i);
    s["connected"] = sensorPresent[i];
    if (isnan(sensorTempsC[i])) s["tempc"] = nullptr;
    else s["tempc"] = sensorTempsC[i];
  }
  if (oneWireBootDiag.measured) {
    JsonObject diag = doc.createNestedObject("bus_diag");
    diag["measured"] = true;
    diag["rise_us"] = oneWireBootDiag.riseMedianUs;
    JsonArray samples = diag.createNestedArray("rise_samples_us");
    for (uint8_t i = 0; i < 3; i++) samples.add(oneWireBootDiag.riseSamplesUs[i]);
    diag["idle_high"] = oneWireBootDiag.idleHigh;
    diag["driven_low_ok"] = oneWireBootDiag.drivenLowOk;
    diag["reset_ok"] = oneWireBootDiag.resetOk;
    diag["pres_start_us"] = oneWireBootDiag.presStartUs;
    diag["pres_end_us"] = oneWireBootDiag.presEndUs;
    diag["read_delay_us"] = oneWireBootDiag.readDelayUs;
  }
  webSendJsonDoc(req, doc);
}

static void handleApiWater(WebReq req) {
  StaticJsonDocument<128> doc;
  doc["enabled"] = false;
  webSendJsonDoc(req, doc);
}

static void handleApiScanSensors(WebReq req) {
  if (!config.sensorNetworkEnabled) {
    webSendError(req, "sensor network feature is disabled", 400);
    return;
  }
  webRequestSensorScan = true;
  setStatusMessage("scan queued", 1200);
  webSendOk(req, "scan queued");
}

static void handlePostSensorRename(WebReq req) {
  if (!webHasArg(req, "index") || !webHasArg(req, "name")) {
    webSendError(req, "missing index or name", 400); return;
  }
  uint8_t index1 = (uint8_t)webArg(req, "index").toInt();
  String name = webArg(req, "name");
  name.trim();
  if (!setSensorNameByIndex(index1, name.c_str())) { webSendError(req, "rename failed", 400); return; }
  setStatusMessage("sensor renamed", 1500);
  webSendOk(req, "sensor renamed");
}

static void sensorsRoutes() {
  webOn("/api/temps",          HTTP_GET,  handleApiTemps);
  webOn("/api/water",          HTTP_GET,  handleApiWater);
  webOn("/api/sensors/scan",   HTTP_POST, handleApiScanSensors);
  webOn("/api/sensors/rename", HTTP_POST, handlePostSensorRename);
}

static void sensorsDeferred() {
  if (webRequestSensorScan) {
    webRequestSensorScan = false;
    if (config.sensorNetworkEnabled) {
      setStatusMessage("scan running", 1200);
      scanSensors(true);
      yield();
      readTemperatures();
      lastSensorSampleMs = millis();
      yield();
    }
  }
}

void registerSensorsUiHooks() {
  setMetricsNamePrefix("temp");
  setMetricsExtra(sensorsMetricsExtra);
  setDisplayBodyRenderer(sensorsDisplayBody);
  setWebStatusJsonFn(sensorsStatusJson);
  setWebConfigJsonFn(sensorsConfigJson);
  setWebConsoleHelpFn(sensorsHelp);
  setWebExtraRoutesFn(sensorsRoutes);
  setWebDeferredFn(sensorsDeferred);
}
