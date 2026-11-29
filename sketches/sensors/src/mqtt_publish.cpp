// mqtt_publish.cpp -- sensor/water domain publish functions
#include "mqtt_publish.h"
#include "platform_compat.h"
#include <ArduinoJson.h>
#include "app_state.h"
#include "app_config.h"
#include "sensor_names.h"
#ifdef SHARED_LIB_USE_WATER_PROBE
#include "water_probe.h"
#endif
#include "sensor_bus.h"
#include "util.h"
#include "mqtt_client.h"
#include "display_ui.h"
#include "console_log.h"

void publishAggregateStatus() {
  Serial.print("heartbeat: mqtt connected=");
  Serial.println(mqtt.connected());
  if (!mqtt.connected()) {
    consoleLog(CLOG_WARN, "[TX] publishAggregateStatus: MQTT not connected, skipping.");
    return;
  }

  DynamicJsonDocument doc(2560);
  doc["type"]             = "status";
  doc["id"]               = safeDeviceId();
  doc["chipid"]           = getChipIdHex();
  doc["mac"]              = WiFi.macAddress();
  doc["online"]           = true;
  doc["build_version"]    = buildVersion;

  doc["ssid"]             = WiFi.SSID();
  doc["rssidbm"]          = WiFi.RSSI();
  doc["ip"]               = ipToString(WiFi.localIP());

  doc["freeheap"]         = ESP.getFreeHeap();
  doc["uptime_s"]         = millis() / 1000UL;
  doc["wdt_resets"]       = wdtResetCount;
  doc["mqttpublishcount"] = mqttPublishCount;
  doc["prometheusport"]   = config.prometheusPort;

  if (config.sensorNetworkEnabled) {
    doc["sensorcount"]      = sensorCount;
    doc["simulated"]        = useFakeSensors;
    doc["networkdetected"]  = sensorNetworkDetected;
  }

  String ts = currentTimestampString();
  if (ts.length()) doc["timestamp"] = ts;

#ifdef SHARED_LIB_USE_WATER_PROBE
  if (config.waterProbeEnabled) {
    appendWaterToJson(doc);
  }
#endif

  if (config.sensorNetworkEnabled) {
    JsonArray sensors = doc.createNestedArray("sensors");
    for (uint8_t i = 0; i < sensorCount; i++) {
      JsonObject s = sensors.createNestedObject();
      s["index"]     = i + 1;
      s["name"]      = sensorNames[i];
      s["address"]   = sensorAddressString(i);
      s["connected"] = sensorPresent[i];
      if (!isnan(sensorTempsC[i])) {
        s["tempc"] = sensorTempsC[i];
        s["tempf"] = sensorTempsC[i] * 9.0f / 5.0f + 32.0f;
      }
    }
  }

  Serial.print("[MQTT] aggregate doc size=");
  Serial.println(measureJson(doc));

  if (publishJsonDocToTopic(statusTopic, doc, false)) {
    setStatusMessage("publishing agg", 1500);
  }
}

void publishPerSensorStatus(uint8_t i) {
  if (!config.sensorNetworkEnabled) return;
  if (!mqtt.connected() || i >= sensorCount) return;

  DynamicJsonDocument doc(1024);
  doc["type"]      = "sensor";
  doc["id"]        = safeDeviceId();
  doc["online"]    = true;
  doc["index"]     = i + 1;
  doc["name"]      = sensorNames[i];
  doc["address"]   = sensorAddressString(i);
  doc["connected"] = sensorPresent[i];
  doc["simulated"] = useFakeSensors;

  String ts = currentTimestampString();
  if (ts.length()) doc["timestamp"] = ts;

  if (!isnan(sensorTempsC[i])) {
    doc["tempc"] = sensorTempsC[i];
    doc["tempf"] = sensorTempsC[i] * 9.0f / 5.0f + 32.0f;
  }

  String topic = String(config.sensorBaseTopic) + "/" +
                 sanitizeTopicPart(safeDeviceId()) + "/sensor/" +
                 sanitizeTopicPart(sensorNames[i]);

  if (!publishJsonDocToTopic(topic.c_str(), doc, false)) {
    Serial.print("[MQTT] per-sensor publish failed index=");
    Serial.println(i + 1);
  }
}

void publishPerSensorStatuses() {
  if (!config.sensorNetworkEnabled) return;
  for (uint8_t i = 0; i < sensorCount; i++)
    publishPerSensorStatus(i);
}

void publishWaterStatus() {
#ifdef SHARED_LIB_USE_WATER_PROBE
  if (!config.waterProbeEnabled) return;
  if (!mqtt.connected()) {
    consoleLog(CLOG_WARN, "[TX] publishWaterStatus: MQTT not connected.");
    return;
  }

  DynamicJsonDocument doc(1024);
  doc["type"]   = "water";
  doc["id"]     = safeDeviceId();
  doc["online"] = true;

  String ts = currentTimestampString();
  if (ts.length()) doc["timestamp"] = ts;

  appendWaterToJson(doc);

  if (!publishJsonDocToTopic(waterTopic, doc, false)) {
    Serial.println("[MQTT] water publish failed");
  }
#endif
}

void publishCommandResult(const char* type, bool ok, const char* msg) {
  if (!mqtt.connected()) return;

  DynamicJsonDocument reply(512);
  reply["type"]    = type ? type : "result";
  reply["id"]      = safeDeviceId();
  reply["ok"]      = ok;
  reply["message"] = msg ? msg : "";

  if (!publishJsonDocToTopic(resultsTopic, reply, false)) {
    Serial.println("[MQTT] command result publish failed");
  }
}

void initialSampleAndPublish() {
  consoleLog(CLOG_INFO, "Boot: initial sample and publish starting.");
  if (config.sensorNetworkEnabled) {
    scanSensors(true);
    readTemperatures();
  }
#ifdef SHARED_LIB_USE_WATER_PROBE
  if (config.waterProbeEnabled) {
    beginWaterSample();
  }
#endif
  publishAggregateStatus();
  if (config.sensorNetworkEnabled) {
    publishPerSensorStatuses();
  }
  mqttOnlinePublished = true;
  consoleLog(CLOG_INFO, "Boot: initial publish complete.");
}
