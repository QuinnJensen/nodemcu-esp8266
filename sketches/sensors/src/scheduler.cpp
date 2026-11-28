// scheduler.cpp
#include "scheduler.h"
#include "app_state.h"
#include "app_config.h"
#include "sensor_bus.h"
#ifdef SHARED_LIB_USE_WATER_PROBE
#include "water_probe.h"
#endif
#include "mqtt_publish.h"
#include "pins_and_constants.h"

// Two-phase async sensor read state
static bool waitingToCollect = false;

void runScheduledTasks() {
  unsigned long now = millis();

#ifdef SHARED_LIB_USE_WATER_PROBE
  // Drive the non-blocking water probe state machine every tick
  if (config.waterProbeEnabled) {
    updateWaterSample();
  }
  const bool probing = waterProbing;
#else
  const bool probing = false;
#endif

  // Phase 2: collect temperature results 800ms after conversion was requested
  if (config.sensorNetworkEnabled) {
    if (waitingToCollect && conversionPending &&
        now - conversionRequestedMs >= 800) {
      collectTemperatureResults();
      publishPerSensorStatuses();
      waitingToCollect = false;
    }

    // Sensor heartbeat: scan + fire async conversion
    // Delay if water probe is currently active to prevent LED/timing conflicts
    if (now - lastSensorHeartbeatMs >= sensorheartbeatintervalms && !probing) {
      Serial.println("sample sensors");
      scanSensors();
      requestTemperatureConversion();
      waitingToCollect = true;
      lastSensorHeartbeatMs = now;
    }
  } else {
    waitingToCollect = false;
  }

  // Water heartbeat is driven internally by updateWaterSample() every 15 seconds

  if (now - lastAggregateHeartbeatMs >= aggregateheartbeatintervalms) {
    Serial.println("heartbeat");
    publishAggregateStatus();
    lastAggregateHeartbeatMs = now;
  }

  uint8_t visibleRows = config.waterProbeEnabled ? 2 : 3;
  static unsigned long lastSensorScroll = 0;
  if (sensorCount > visibleRows) {
    if (now - lastSensorScroll >= 3000) {
      displayStartSensor = (displayStartSensor + visibleRows) % sensorCount;
      lastSensorScroll = now;
    }
  } else {
    displayStartSensor = 0;
  }

  static unsigned long lastRssiUpdate = 0;
  if (WiFi.isConnected() && now - lastRssiUpdate >= 1000) {
    lastRssi = WiFi.RSSI();
    lastRssiUpdate = now;
  }
}
