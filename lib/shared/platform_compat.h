#pragma once
#include <Arduino.h>

#ifdef ESP32
  #include <WiFi.h>
  class AsyncWebServer;
  using WebServerType = AsyncWebServer;

  inline String getChipIdHex() {
    return String((uint32_t)(ESP.getEfuseMac() & 0xFFFFFFFFUL), HEX);
  }
  inline void feedWatchdog() { yield(); }
  inline void wifiDisableSleep() { WiFi.setSleep(false); }
#else
  #include <ESP8266WiFi.h>
  #include <ESP8266WebServer.h>
  using WebServerType = ESP8266WebServer;

  inline String getChipIdHex() {
    return String(ESP.getChipId(), HEX);
  }
  inline void feedWatchdog() { ESP.wdtFeed(); }
  inline void wifiDisableSleep() { WiFi.setSleepMode(WIFI_NONE_SLEEP); }
#endif
