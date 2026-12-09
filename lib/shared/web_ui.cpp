// web_ui.cpp - shared web UI plumbing
// ESP32 uses ESPAsyncWebServer; ESP8266 uses ESP8266WebServer to preserve RAM.
#include "web_ui.h"
#include <LittleFS.h>
#include "platform_compat.h"
#include "app_state.h"
#include "app_config.h"
#include "mqtt_client.h"
#include "util.h"
#include "console_log.h"
#include "display_ui.h"
#ifdef SHARED_LIB_USE_ONEWIRE
#include "sensor_bus.h"
#endif

static WebStatusJsonFn   sStatusFn  = nullptr;
static WebConfigJsonFn   sConfigFn  = nullptr;
static WebConsoleHelpFn  sHelpFn    = nullptr;
static WebExtraRoutesFn  sRoutesFn  = nullptr;
static WebDeferredFn     sDeferFn   = nullptr;

void setWebStatusJsonFn(WebStatusJsonFn fn)   { sStatusFn = fn; }
void setWebConfigJsonFn(WebConfigJsonFn fn)   { sConfigFn = fn; }
void setWebConsoleHelpFn(WebConsoleHelpFn fn) { sHelpFn   = fn; }
void setWebExtraRoutesFn(WebExtraRoutesFn fn) { sRoutesFn = fn; }
void setWebDeferredFn(WebDeferredFn fn)       { sDeferFn  = fn; }

static volatile bool webSaveConfigPending   = false;
static volatile bool webMqttReloadPending   = false;
static volatile bool webSensorRescanPending = false;
static bool rebootPending = false;
static unsigned long rebootRequestedMs = 0;

#ifdef ESP32
static const uint32_t kMinStreamHeap = 32768;
static const uint8_t  kMaxStreams    = 2;
static uint8_t sActiveStreams = 0;

void webOn(const char* uri, WebMethod method, WebRouteFn fn) {
  webServer.on(uri, method, [fn](AsyncWebServerRequest* r) { fn(r); });
}

bool webHasArg(WebReq req, const char* name) {
  return req && name && (req->hasParam(name, true) || req->hasParam(name));
}

String webArg(WebReq req, const char* name) {
  if (!req || !name) return String();
  if (req->hasParam(name, true)) return req->getParam(name, true)->value();
  if (req->hasParam(name))       return req->getParam(name)->value();
  return String();
}

void webSendJsonDoc(WebReq req, JsonDocument& doc, int code) {
  String out;
  out.reserve(measureJson(doc) + 1);
  serializeJson(doc, out);
  req->send(code, "application/json", out);
}

static bool streamLittleFsFile(WebReq req, const char* path, const char* contentType) {
  String gzPath = String(path) + ".gz";
  if (!LittleFS.exists(gzPath) && !LittleFS.exists(path)) return false;
  if (sActiveStreams >= kMaxStreams || ESP.getFreeHeap() < kMinStreamHeap) {
    AsyncWebServerResponse* res = req->beginResponse(503, "text/plain", "busy");
    res->addHeader("Retry-After", "2");
    req->send(res);
    return true;
  }
  sActiveStreams = (uint8_t)(sActiveStreams + 1);
  req->onDisconnect([]() {
    if (sActiveStreams > 0) sActiveStreams = (uint8_t)(sActiveStreams - 1);
  });
  req->send(LittleFS, path, contentType);
  return true;
}

static void webSendText(WebReq req, int code, const char* type, const char* body) {
  req->send(code, type, body);
}
#else
void webOn(const char* uri, WebMethod method, WebRouteFn fn) {
  webServer.on(uri, method, [fn]() { fn(nullptr); });
}

bool webHasArg(WebReq, const char* name) {
  return name && webServer.hasArg(name);
}

String webArg(WebReq, const char* name) {
  return name ? webServer.arg(name) : String();
}

void webSendJsonDoc(WebReq, JsonDocument& doc, int code) {
  size_t len = measureJson(doc);
  webServer.setContentLength(len);
  webServer.send(code, "application/json", "");
  serializeJson(doc, webServer.client());
  yield();
}

static bool streamLittleFsFile(WebReq, const char* path, const char* contentType) {
  String gzPath = String(path) + ".gz";
  const char* openPath = LittleFS.exists(gzPath) ? gzPath.c_str() : path;
  if (!LittleFS.exists(openPath)) return false;
  File f = LittleFS.open(openPath, "r");
  if (!f) return false;
  webServer.streamFile(f, contentType);
  f.close();
  yield();
  return true;
}

static void webSendText(WebReq, int code, const char* type, const char* body) {
  webServer.send(code, type, body);
}
#endif

void webSendOk(WebReq req, const char* msg) {
  StaticJsonDocument<192> doc;
  doc["ok"] = true;
  doc["message"] = msg ? msg : "ok";
  webSendJsonDoc(req, doc, 200);
}

void webSendError(WebReq req, const char* msg, int code) {
  StaticJsonDocument<192> doc;
  doc["ok"] = false;
  doc["message"] = msg ? msg : "error";
  webSendJsonDoc(req, doc, code);
}

static void handleHomePage(WebReq req) {
  if (streamLittleFsFile(req, "/index.html", "text/html; charset=utf-8")) return;
  webSendText(req, 500, "text/plain", "index.html missing from LittleFS");
}

static void handleApiStatus(WebReq req) {
  DynamicJsonDocument doc(2048);
  doc["id"]              = safeDeviceId();
  doc["ssid"]            = WiFi.SSID();
  doc["ip"]              = ipToString(WiFi.localIP());
  doc["wifi_connected"]  = (WiFi.status() == WL_CONNECTED);
  doc["mqtt_connected"]  = mqtt.connected();
  doc["rssidbm"]         = WiFi.RSSI();
  doc["freeheap"]        = ESP.getFreeHeap();
  doc["prometheusport"]  = config.prometheusPort;
  doc["uptime_ms"]       = millis() - bootMillis;
  doc["wdt_resets"]      = wdtResetCount;
  doc["last_status"]     = lastStatusMsg;
  doc["last_rx_type"]    = lastRxType;
  doc["build_version"]   = buildVersion;
  doc["chipid"]          = getChipIdHex();
#ifdef ESP32
  doc["platform"]        = "esp32c3";
#else
  doc["platform"]        = "esp8266";
#endif
  doc["timezone"]        = config.timezone;
  String ts = currentTimestampString();
  if (ts.length()) doc["timestamp"] = ts;
  if (sStatusFn) sStatusFn(doc);
  webSendJsonDoc(req, doc);
}

static void handleApiConfig(WebReq req) {
  DynamicJsonDocument doc(2048);
  doc["mqtthost"]          = config.mqttHost;
  doc["mqttport"]          = config.mqttPort;
  doc["mcubasetopic"]      = config.mcuBaseTopic;
  doc["sensorbasetopic"]   = config.sensorBaseTopic;
  doc["deviceid"]          = safeDeviceId();
  doc["prometheusport"]    = config.prometheusPort;
  doc["led_enabled"]       = config.ledEnabled;
  doc["water_probe_enabled"]   = config.waterProbeEnabled;
  doc["sensor_network_enabled"] = config.sensorNetworkEnabled;
  doc["simulated_sensors_enabled"] = config.simulatedSensorsEnabled;
  doc["timezone"]          = config.timezone;

  JsonObject topics = doc.createNestedObject("topics");
  topics["command"] = commandTopic;
  topics["status"]  = statusTopic;
  topics["results"] = resultsTopic;

  if (sConfigFn) sConfigFn(doc);
  webSendJsonDoc(req, doc);
}

static void handleApiFsList(WebReq req) {
  DynamicJsonDocument doc(2048);
  JsonArray files = doc.createNestedArray("files");
#ifdef ESP32
  doc["total_bytes"] = (uint32_t)LittleFS.totalBytes();
  doc["used_bytes"]  = (uint32_t)LittleFS.usedBytes();
  File root = LittleFS.open("/");
  if (root && root.isDirectory()) {
    File entry = root.openNextFile();
    while (entry) {
      if (!entry.isDirectory()) {
        JsonObject f = files.createNestedObject();
        f["name"] = String(entry.name());
        f["size"] = (uint32_t)entry.size();
      }
      entry.close();
      entry = root.openNextFile();
    }
  }
#else
  FSInfo info;
  LittleFS.info(info);
  doc["total_bytes"] = info.totalBytes;
  doc["used_bytes"]  = info.usedBytes;
  Dir dir = LittleFS.openDir("/");
  while (dir.next()) {
    JsonObject f = files.createNestedObject();
    f["name"] = dir.fileName();
    f["size"] = dir.fileSize();
  }
#endif
  webSendJsonDoc(req, doc);
}

static void handleApiFsFile(WebReq req) {
  if (!webHasArg(req, "path")) { webSendError(req, "missing path", 400); return; }
  String path = webArg(req, "path");
  if (!path.startsWith("/")) path = "/" + path;
  if (!streamLittleFsFile(req, path.c_str(), "text/plain; charset=utf-8")) {
    webSendError(req, "file not found", 404);
  }
}

static void handleApiConsoleLog(WebReq req) {
  uint32_t afterSeq = 0;
  if (webHasArg(req, "after"))
    afterSeq = (uint32_t)webArg(req, "after").toInt();
  DynamicJsonDocument doc(13312);
  JsonArray entries = doc.createNestedArray("entries");
  uint32_t latestSeq = appendConsoleLogJson(entries, afterSeq);
  doc["seq"] = latestSeq;
  webSendJsonDoc(req, doc);
}

static void handlePostConsoleCommand(WebReq req) {
  if (!webHasArg(req, "cmd")) { webSendError(req, "missing cmd", 400); return; }
  String cmd = webArg(req, "cmd");
  cmd.trim();
  if (!cmd.length()) { webSendError(req, "empty command", 400); return; }
  consoleLog(CLOG_RX, ("[console] " + cmd).c_str());
  if (cmd.startsWith("/")) {
    if (cmd.equalsIgnoreCase("/help")) {
      consoleLog(CLOG_INFO, "Console \xe2\x80\x94 available commands:");
      consoleLog(CLOG_INFO, "  /help   \xe2\x80\x94 show this message");
      consoleLog(CLOG_INFO, "  /status \xe2\x80\x94 log current node status");
      consoleLog(CLOG_INFO, "  /clear  \xe2\x80\x94 clear the console display (UI only)");
      if (sHelpFn) sHelpFn();
      consoleLog(CLOG_INFO, "Or paste a raw JSON command, e.g. {\"command\":\"status\"}");
      webSendOk(req, "help sent");
      return;
    }
    if (cmd.equalsIgnoreCase("/status")) {
      consoleLog(CLOG_INFO, (String("[status] heap=") + ESP.getFreeHeap() +
                             " uptime=" + (millis()/1000) + "s" +
                             " mqtt=" + (mqtt.connected() ? "up" : "down") +
                             " wifi=" + (WiFi.status()==WL_CONNECTED ? "up" : "down")).c_str());
      webSendOk(req, "status logged");
      return;
    }
    if (cmd.equalsIgnoreCase("/clear")) { webSendOk(req, "clear"); return; }
    String word = cmd.substring(1);
    word.trim();
    if (word.length()) {
      webConsoleCommandPending = String("{\"command\":\"") + word + "\"}";
      webSendOk(req, "command queued");
      return;
    }
    consoleLog(CLOG_WARN, ("Unknown command: " + cmd).c_str());
    webSendError(req, ("Unknown command: " + cmd).c_str(), 400);
    return;
  }
  if (cmd.indexOf('{') < 0 && cmd.indexOf(' ') < 0) {
    webConsoleCommandPending = String("{\"command\":\"") + cmd + "\"}";
    webSendOk(req, "command queued");
    return;
  }
  webConsoleCommandPending = cmd;
  webSendOk(req, "command queued");
}

static void handlePostServicesConfig(WebReq req) {
  bool changed = false;
  bool mqttChanged = false;
  if (webHasArg(req, "mqtthost"))          { bool c = setMqttHostValue(webArg(req, "mqtthost").c_str()); changed |= c; mqttChanged |= c; }
  if (webHasArg(req, "mqttport"))          { bool c = setMqttPortValue((uint16_t)webArg(req, "mqttport").toInt()); changed |= c; mqttChanged |= c; }
  if (webHasArg(req, "mcubasetopic"))      { bool c = setMcuBaseTopicValue(webArg(req, "mcubasetopic").c_str()); changed |= c; mqttChanged |= c; }
  if (webHasArg(req, "sensorbasetopic"))   { bool c = setSensorBaseTopicValue(webArg(req, "sensorbasetopic").c_str()); changed |= c; mqttChanged |= c; }
  if (webHasArg(req, "deviceid"))          { bool c = setDeviceIdValue(webArg(req, "deviceid").c_str()); changed |= c; mqttChanged |= c; }
  if (webHasArg(req, "prometheusport"))    changed |= setPrometheusPortValue((uint16_t)webArg(req, "prometheusport").toInt());

  webSaveConfigPending = true;
  if (mqttChanged) webMqttReloadPending = true;

  setStatusMessage(changed ? "services saved" : "services unchanged", 1500);
  webSendOk(req, "services saved");
}

static void handlePostTimeConfig(WebReq req) {
  if (!webHasArg(req, "timezone")) { webSendError(req, "missing timezone", 400); return; }
  String tz = webArg(req, "timezone");
  tz.trim();
  if (!tz.length()) { webSendError(req, "timezone empty", 400); return; }
  if (!setTimezoneValue(tz.c_str())) { webSendError(req, "invalid timezone", 400); return; }
  webSaveConfigPending = true;
  setStatusMessage("tz saved", 1500);
  consoleLog(CLOG_INFO, (String("[cfg] timezone -> ") + config.timezone).c_str());
  webSendOk(req, "timezone saved");
}

static void handlePostDisplayConfig(WebReq req) {
  if (!webHasArg(req, "led_enabled")) { webSendError(req, "missing led_enabled", 400); return; }
  String val = webArg(req, "led_enabled");
  bool enabled = (val == "1" || val.equalsIgnoreCase("true"));
  setLedEnabled(enabled);
  webSaveConfigPending = true;
  setStatusMessage(enabled ? "LED enabled" : "LED disabled", 1500);
  webSendOk(req, enabled ? "LED enabled" : "LED disabled");
}

static void handlePostFeaturesConfig(WebReq req) {
  bool changed = false;
  if (webHasArg(req, "water_probe_enabled")) {
    String val = webArg(req, "water_probe_enabled");
    bool enabled = (val == "1" || val.equalsIgnoreCase("true"));
    if (config.waterProbeEnabled != enabled) {
      config.waterProbeEnabled = enabled;
      changed = true;
    }
  }
  if (webHasArg(req, "sensor_network_enabled")) {
    String val = webArg(req, "sensor_network_enabled");
    bool enabled = (val == "1" || val.equalsIgnoreCase("true"));
    if (config.sensorNetworkEnabled != enabled) {
      config.sensorNetworkEnabled = enabled;
      changed = true;
    }
  }
  bool simChanged = false;
  if (webHasArg(req, "simulated_sensors_enabled")) {
    String val = webArg(req, "simulated_sensors_enabled");
    bool enabled = (val == "1" || val.equalsIgnoreCase("true"));
    if (config.simulatedSensorsEnabled != enabled) {
      config.simulatedSensorsEnabled = enabled;
      changed = true;
      simChanged = true;
    }
  }
  if (changed) {
    webSaveConfigPending = true;
    setStatusMessage("features saved", 1500);
#ifdef SHARED_LIB_USE_ONEWIRE
    if (simChanged && config.sensorNetworkEnabled) {
      webSensorRescanPending = true;
    }
#endif
  }
  webSendOk(req, "features saved");
}

static void handlePostSystemReboot(WebReq req) {
  rebootPending = true;
  rebootRequestedMs = millis();
  setStatusMessage("rebooting...", 2000);
  consoleLog(CLOG_WARN, "[web] Reboot requested");
  webSendOk(req, "rebooting");
}

static void handleApiWifiScan(WebReq req) {
  DynamicJsonDocument doc(2048);
  doc["current_ssid"]  = WiFi.SSID();
  doc["current_bssid"] = WiFi.BSSIDstr();
  doc["current_rssi"]  = WiFi.RSSI();
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) {
    WiFi.scanNetworks(true);
    doc["scanning"] = true;
    webSendJsonDoc(req, doc);
    return;
  }
  if (n == WIFI_SCAN_RUNNING) {
    doc["scanning"] = true;
    webSendJsonDoc(req, doc);
    return;
  }
  doc["scanning"] = false;
  JsonArray aps = doc.createNestedArray("aps");
  for (int i = 0; i < n; i++) {
    JsonObject ap = aps.createNestedObject();
    ap["ssid"]    = WiFi.SSID(i);
    ap["bssid"]   = WiFi.BSSIDstr(i);
    ap["rssi"]    = WiFi.RSSI(i);
    ap["channel"] = WiFi.channel(i);
  }
  WiFi.scanDelete();
  webSendJsonDoc(req, doc);
}

static void handleStaticOrNotFound(WebReq req, const String& url) {
  if (url.startsWith("/api/")) { webSendError(req, "not found", 404); return; }
  String type = "text/plain";
  if      (url.endsWith(".css"))  type = "text/css; charset=utf-8";
  else if (url.endsWith(".js"))   type = "application/javascript; charset=utf-8";
  else if (url.endsWith(".html")) type = "text/html; charset=utf-8";
  else if (url.endsWith(".svg"))  type = "image/svg+xml";
  else if (url.endsWith(".png"))  type = "image/png";
  else if (url.endsWith(".json")) type = "application/json";
  if (streamLittleFsFile(req, url.c_str(), type.c_str())) return;
  handleHomePage(req);
}

void startMainWebUi() {
  webOn("/",                    HTTP_GET,  handleHomePage);
  webOn("/index.html",          HTTP_GET,  handleHomePage);
  webOn("/api/status",          HTTP_GET,  handleApiStatus);
  webOn("/api/config",          HTTP_GET,  handleApiConfig);
  webOn("/api/fs/list",         HTTP_GET,  handleApiFsList);
  webOn("/api/fs/file",         HTTP_GET,  handleApiFsFile);
  webOn("/api/console/log",     HTTP_GET,  handleApiConsoleLog);
  webOn("/api/console/command", HTTP_POST, handlePostConsoleCommand);
  webOn("/api/config/services", HTTP_POST, handlePostServicesConfig);
  webOn("/api/config/display",  HTTP_POST, handlePostDisplayConfig);
  webOn("/api/config/features", HTTP_POST, handlePostFeaturesConfig);
  webOn("/api/config/time",     HTTP_POST, handlePostTimeConfig);
  webOn("/api/system/reboot",   HTTP_POST, handlePostSystemReboot);
  webOn("/api/wifi/scan",       HTTP_GET,  handleApiWifiScan);
  if (sRoutesFn) sRoutesFn();
#ifdef ESP32
  webServer.onNotFound([](AsyncWebServerRequest* req) {
    handleStaticOrNotFound(req, req->url());
  });
#else
  webServer.onNotFound([]() {
    handleStaticOrNotFound(nullptr, webServer.uri());
  });
#endif
  webServer.begin();
}

void serviceMainWebUi() {
#ifndef ESP32
  webServer.handleClient();
#endif
}

void serviceDeferredWebActions() {
  if (sDeferFn) sDeferFn();
  if (webSaveConfigPending) {
    webSaveConfigPending = false;
    saveConfig();
  }
  if (webMqttReloadPending) {
    webMqttReloadPending = false;
    notifyMqttConfigChanged();
  }
#ifdef SHARED_LIB_USE_ONEWIRE
  if (webSensorRescanPending) {
    webSensorRescanPending = false;
    scanSensors(true);
  }
#endif
  if (webConsoleCommandPending.length()) {
    String cmd = webConsoleCommandPending;
    webConsoleCommandPending = "";
    extern void handleCommandJson(const String&);  // sketch must define
    handleCommandJson(cmd);
  }
  if (rebootPending && (millis() - rebootRequestedMs >= 250)) {
    rebootPending = false;
    ESP.restart();
  }
}
