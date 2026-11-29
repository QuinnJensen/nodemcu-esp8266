#include <Arduino.h>
#include <LittleFS.h>
#include <Wire.h>

#include "platform_compat.h"
#include "pins_and_constants.h"
#include "app_config.h"
#include "app_state.h"
#include "util.h"
#include "sensor_names.h"
#include "sensor_bus.h"
#include "wifi_portal.h"
#include "web_ui.h"
#include "metrics_server.h"
#include "mqtt_client.h"
#include "mqtt_publish.h"
#include "display_ui.h"
#include "scheduler.h"
#include "mqtt_commands.h"
#include "console_log.h"
#include "ota_update.h"

void registerSensorsUiHooks();

static TaskHandle_t sDisplayTaskHandle = nullptr;
static volatile bool sOtaUpdating = false;

static void onOtaStartStopDisplay() {
  sOtaUpdating = true;
}

static void displayTask(void* param) {
  (void)param;
  for (;;) {
    if (!sOtaUpdating) {
      updateDisplayUi();
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

static void onMqttConnected() {
  if (config.sensorNetworkEnabled) {
    scanSensors(true);
    readTemperatures();
  }
  publishAggregateStatus();
  if (config.sensorNetworkEnabled) {
    publishPerSensorStatuses();
  }
  mqttOnlinePublished = true;
}

static void onMqttMessage(const String& topic, const String& payload) {
  lastRxRaw = payload;
  if (topic == commandTopic) handleCommandJson(payload);
  else lastRxType = "other";
}

static void onMqttPublish(const char* topic, const char* payload, size_t len, bool ok) {
  String line;
  line.reserve(20 + (topic ? strlen(topic) : 0) + len);
  line += ok ? "PUB " : "PUB-FAIL ";
  if (topic) line += topic;
  line += ' ';
  if (payload && len) line.concat(payload, len);
  consoleLog(ok ? CLOG_TX : CLOG_WARN, line);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  bootMillis = millis();

  wifiDisableSleep();
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  initDisplayUi();
  registerSensorsUiHooks();
  setStatusMessage("booting", 1500);

  {
    WifiPortalDisplay dpCb;
    dpCb.showPortal    = showPortalScreen;
    dpCb.showCountdown = showStartupReconfigCountdown;
    dpCb.setStatus     = setStatusMessage;
    setWifiPortalDisplayCallbacks(dpCb);
  }
  {
    MqttClientDisplay mqCb;
    mqCb.kickSpinner = kickActivitySpinner;
    mqCb.setStatus   = setStatusMessage;
    setMqttClientDisplayCallbacks(mqCb);
  }

  setMqttMessageHandler(onMqttMessage);
  setMqttConnectedHandler(onMqttConnected);
  setMqttPublishLogger(onMqttPublish);

  if (!LittleFS.begin(true)) setStatusMessage("LittleFS fail", 3000);

  loadConfig();
  config.waterProbeEnabled = false;
  setupTimeHelpers();

  initSensorBus();
  loadSensorNames();
  initMqttClient();
  setOtaStartCallback(onOtaStartStopDisplay);
  initOtaUpdate();

  runStartupPortalIfNeeded("c3");

  wifiDisableSleep();
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  startMainWebUi();
  startMetricsServer();
  startMqttIfWifiReady();

  xTaskCreate(displayTask, "display_ui", 4096, nullptr, 1, &sDisplayTaskHandle);
}

void loop() {
  serviceOtaUpdate();
  serviceWifiPortal();
  serviceMainWebUi();
  serviceMetricsServer();
  serviceMqttClient();
  serviceDeferredWebActions();
  runScheduledTasks();
  vTaskDelay(pdMS_TO_TICKS(5));
}
