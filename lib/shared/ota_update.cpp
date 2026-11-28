// ota_update.cpp - shared Over-The-Air update logic
#include "ota_update.h"
#include <ArduinoOTA.h>
#ifdef ESP32
  #include <Update.h>
#else
  #include <ESP8266HTTPUpdateServer.h>
  static ESP8266HTTPUpdateServer httpUpdater;
#endif
#include "app_state.h"
#include "display_ui.h"
#include "util.h"

static OtaNotifyFn sStartCb = nullptr;

void setOtaStartCallback(OtaNotifyFn fn) { sStartCb = fn; }

static void onOtaStart() {
  // Notify the sketch to stop sensitive hardware (SSR, radio, etc)
  if (sStartCb) sStartCb();
  
  String type = (ArduinoOTA.getCommand() == U_FLASH) ? "Sketch" : "Filesystem";
  Serial.print("[OTA] Start updating ");
  Serial.println(type);
  showOtaProgress(type.c_str(), 0, 100);
}

static void onOtaProgress(unsigned int progress, unsigned int total) {
  showOtaProgress(nullptr, progress, total);
}

static void onOtaEnd() {
  Serial.println("\n[OTA] End");
  showOtaProgress("Complete! Rebooting...", 100, 100);
}

static void onOtaError(ota_error_t error) {
  Serial.printf("[OTA] Error[%u]: ", error);
  const char* msg = "Error";
  if (error == OTA_AUTH_ERROR) msg = "Auth Failed";
  else if (error == OTA_BEGIN_ERROR) msg = "Begin Failed";
  else if (error == OTA_CONNECT_ERROR) msg = "Connect Failed";
  else if (error == OTA_RECEIVE_ERROR) msg = "Receive Failed";
  else if (error == OTA_END_ERROR) msg = "End Failed";
  Serial.println(msg);
  showOtaProgress(msg, 0, 100);
}

void initOtaUpdate() {
  // 1. Setup ArduinoOTA (Network Push)
  ArduinoOTA.setHostname(safeDeviceId().c_str());
  ArduinoOTA.onStart(onOtaStart);
  ArduinoOTA.onEnd(onOtaEnd);
  ArduinoOTA.onProgress(onOtaProgress);
  ArduinoOTA.onError(onOtaError);
  ArduinoOTA.begin();

  // 2. Setup Web Update Server (Web Upload)
  // Registers /update path on the shared webServer
#ifdef ESP32
  webServer.on("/update", HTTP_GET, []() {
    webServer.send(200, "text/html",
      "<!DOCTYPE html><html><body>"
      "<h3>ESP32 OTA Update</h3>"
      "<form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='firmware'><input type='submit' value='Update Firmware'>"
      "</form></body></html>");
  });
  webServer.on("/update", HTTP_POST, []() {
    bool ok = !Update.hasError();
    webServer.sendHeader("Connection", "close");
    webServer.send(ok ? 200 : 500, "text/plain", ok ? "OK\n" : "FAIL\n");
    delay(250);
    if (ok) ESP.restart();
  }, []() {
    HTTPUpload& upload = webServer.upload();
    if (upload.status == UPLOAD_FILE_START) {
      if (sStartCb) sStartCb();
      int cmd = (upload.name == "filesystem" || upload.filename.indexOf("littlefs") >= 0) ? U_SPIFFS : U_FLASH;
      showOtaProgress(cmd == U_SPIFFS ? "Filesystem" : "Sketch", 0, 100);
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, cmd)) {
        Update.printError(Serial);
      }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        Update.printError(Serial);
      }
    } else if (upload.status == UPLOAD_FILE_END) {
      if (Update.end(true)) {
        showOtaProgress("Complete!", 100, 100);
      } else {
        Update.printError(Serial);
      }
    }
  });
#else
  httpUpdater.setup(&webServer);
#endif
  
  Serial.println("[OTA] Service initialized (/update)");
}

void serviceOtaUpdate() {
  ArduinoOTA.handle();
}
