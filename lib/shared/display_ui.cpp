#include "display_ui.h"
#include "platform_compat.h"
#include <Wire.h>
#ifdef DISPLAY_72X40
  #include <U8g2lib.h>
#else
  #include <Adafruit_GFX.h>
  #include <Adafruit_SSD1306.h>
#endif
#include "app_state.h"
#include "app_config.h"
#include "util.h"
#include "pins_and_constants.h"

static unsigned long centerDotUntilMs = 0;
static DisplayBodyRenderer sBody = nullptr;
static const char* sPortalAp = "Setup";
#ifdef ESP32
static SemaphoreHandle_t sStatusMux = nullptr;
static void lockStatus()   { if (sStatusMux) xSemaphoreTake(sStatusMux, portMAX_DELAY); }
static void unlockStatus() { if (sStatusMux) xSemaphoreGive(sStatusMux); }
#else
static void lockStatus()   {}
static void unlockStatus() {}
#endif

static String formatHeaderLine(const String& deviceId, const String& ssid) {
  String header = deviceId;
  if (ssid.length()) header += " (" + ssid + ")";
  const uint8_t maxChars = 20;
  if (header.length() > maxChars) header = header.substring(0, 17) + "...";
  return header;
}

void setDisplayBodyRenderer(DisplayBodyRenderer r) { sBody = r; }
void setDisplayPortalAp(const char* ap) { if (ap && ap[0]) sPortalAp = ap; }

void showOtaProgress(const char* label, unsigned int progress, unsigned int total) {
#ifdef DISPLAY_72X40
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);
  u8g2.drawStr(0, 8, "OTA Update");
  u8g2.drawStr(0, 18, label ? label : "Progress");
  u8g2.drawFrame(0, 22, 72, 8);
  if (total > 0) {
    int barW = (int)((progress * 68UL) / total);
    if (barW > 68) barW = 68;
    u8g2.drawBox(2, 24, barW, 4);
    char buf[16];
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)((progress * 100UL) / total));
    u8g2.drawStr(0, 39, buf);
  }
  u8g2.sendBuffer();
#else
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);  display.print("OTA Update");
  
  // Progress area (Blue zone starts at y=16)
  display.setCursor(0, 18); display.print(label ? label : "Progress");

  // Progress bar
  display.drawRect(0, 32, 128, 12, SSD1306_WHITE);
  if (total > 0) {
    int barWidth = (progress * 124) / total;
    if (barWidth > 124) barWidth = 124;
    display.fillRect(2, 34, barWidth, 8, SSD1306_WHITE);
    
    // Percentage and stats
    int pct = (progress * 100) / total;
    display.setCursor(0, 50); display.print(pct); display.print("%");
    display.print(" ("); display.print(progress/1024); 
    display.print("/"); display.print(total/1024); display.print(" KB)");
  }
  display.display();
#endif
}

void setBlueLed(bool on) {
  digitalWrite(blueLedPin, on ? LOW : HIGH);
}

void flashBlueLed(unsigned int onMs) {
  if (!config.ledEnabled) return;
  setBlueLed(true);
  delay(onMs);
  setBlueLed(false);
}

void pulseSpinnerDot(unsigned long durationMs) {
  centerDotUntilMs = millis() + durationMs;
}

#ifndef DISPLAY_72X40
static void drawSpinner(int cx, int cy, uint8_t frame) {
  const int dx[8] = { 0,  4, 6,  4,  0, -4, -6, -4};
  const int dy[8] = {-6, -4, 0,  4,  6,  4,  0, -4};
  for (int i = 0; i < 8; i++) {
    int idx = (i + frame) & 0x07;
    int px = cx + dx[idx];
    int py = cy + dy[idx];
    if (i >= 6)      display.fillCircle(px, py, 2, SSD1306_WHITE);
    else if (i >= 3) display.drawCircle(px, py, 1, SSD1306_WHITE);
    else             display.drawPixel(px, py, SSD1306_WHITE);
  }
  if (millis() < centerDotUntilMs)
    display.fillCircle(cx, cy, 2, SSD1306_WHITE);
}
#endif

void showPortalScreen(const char* ssid) {
  if (ssid && ssid[0]) sPortalAp = ssid;
#ifdef DISPLAY_72X40
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);
  u8g2.drawStr(0, 8, "Setup Portal");
  u8g2.drawStr(0, 18, sPortalAp);
  u8g2.drawStr(0, 28, "192.168.4.1");
  u8g2.drawStr(0, 38, "AP active");
  u8g2.sendBuffer();
#else
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);  display.print("Setup Portal");
  display.setCursor(0, 16); display.print("AP "); display.print(sPortalAp);
  display.setCursor(0, 28); display.print("Go to 192.168.4.1");
  display.setCursor(0, 50); display.print("portal active");
  display.display();
#endif
}

void renderDisplay() {
  static uint32_t renderCount = 0;
  if (++renderCount % 10 == 0) Serial.println("[UI] renderDisplay");

#ifdef DISPLAY_72X40
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);

  // Line 1: device id + 9x9 pixel mini-ring spinner with independent center dot
  String hdr = safeDeviceId();
  if (hdr.length() > 12) hdr = hdr.substring(0, 12);
  u8g2.drawStr(0, 8, hdr.c_str());
  {
    const int cx = 67, cy = 4;
    const int dx[8] = { 0,  3, 4,  3,  0, -3, -4, -3};
    const int dy[8] = {-4, -3, 0,  3,  4,  3,  0, -3};
    for (int i = 0; i < 8; i++) {
      int idx = (i + spinnerFrame) & 0x07;
      int px = cx + dx[idx];
      int py = cy + dy[idx];
      if (i >= 6)      u8g2.drawDisc(px, py, 1);
      else if (i >= 4) u8g2.drawPixel(px, py);
    }
    if (millis() < centerDotUntilMs) {
      u8g2.drawDisc(cx, cy, 1);
    }
  }

  // Body hook (lines 2-3: y=18, y=28)
  if (sBody) sBody();

  // Bottom line (y=39): status message or IP
  String statusCopy;
  bool showStatus = false;
  lockStatus();
  if (millis() < statusMsgUntilMs && lastStatusMsg.length()) {
    statusCopy = lastStatusMsg;
    showStatus = true;
  }
  unlockStatus();
  if (showStatus) {
    if (statusCopy.length() > 14) statusCopy = statusCopy.substring(0, 14);
    u8g2.drawStr(0, 39, statusCopy.c_str());
  } else if (WiFi.isConnected()) {
    u8g2.drawStr(0, 39, WiFi.localIP().toString().c_str());
  } else {
    u8g2.drawStr(0, 39, "no ip");
  }
  u8g2.sendBuffer();
#else
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  display.setCursor(0, 0);
  display.print(formatHeaderLine(safeDeviceId(), WiFi.isConnected() ? WiFi.SSID() : "wifi down"));
  drawSpinner(121, 7, spinnerFrame);

  display.setCursor(0, 8);
  display.print("MQTT ");
  display.print(mqtt.connected() ? "up" : "down");
  display.setCursor(64, 8);
  display.print(lastRssi);
  display.print("dBm");

  if (sBody) sBody();

  // Bottom line — IP address or status message
  display.drawFastHLine(0, 55, 128, SSD1306_WHITE);
  display.setCursor(0, 57);
  if (millis() < statusMsgUntilMs && lastStatusMsg.length()) {
    String msg = lastStatusMsg;
    if (msg.length() > 21) msg = msg.substring(0, 21);
    display.print(msg);
  } else if (WiFi.isConnected()) {
    display.print(WiFi.localIP().toString());
  } else {
    display.print("no ip");
  }

  display.display();
#endif
}

void setStatusMessage(const String& msg, unsigned long holdMs) {
  lockStatus();
  lastStatusMsg = msg;
  statusMsgUntilMs = millis() + holdMs;
  unlockStatus();
  Serial.println(msg);
}

void kickActivitySpinner(unsigned long durationMs) {
  mqttTrafficActive = true;
  lastTrafficAnimMs = millis() + durationMs - 1500UL;
  spinnerFrame = (spinnerFrame + 1) & 0x07;
  pulseSpinnerDot(durationMs);
}

void showStartupReconfigCountdown(uint8_t secondsLeft) {
#ifdef DISPLAY_72X40
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);
  u8g2.drawStr(0, 8, "Starting...");
  u8g2.drawStr(0, 18, "Hold BOOT to");
  u8g2.drawStr(0, 28, "reconfig");
  char buf[16];
  snprintf(buf, sizeof(buf), "portal %us", secondsLeft);
  u8g2.drawStr(0, 38, buf);
  u8g2.sendBuffer();
#else
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);  display.print("Starting up...");
  display.setCursor(0, 16); display.print("press FLASH to");
  display.setCursor(0, 28); display.print("reconfig");
  display.setCursor(0, 46); display.print("portal in ");
  display.print(secondsLeft); display.print(" sec");
  display.display();
#endif
}

void initDisplayUi() {
#ifdef ESP32
  if (!sStatusMux) sStatusMux = xSemaphoreCreateMutex();
#endif
#ifdef DISPLAY_72X40
  u8g2.setBusClock(400000);
  u8g2.begin();
  u8g2.clearBuffer();
  u8g2.sendBuffer();
#else
  Wire.begin(i2csda, i2cscl);
  Wire.setClock(100000); // 100kHz standard
  if (!display.begin(SSD1306_SWITCHCAPVCC, oledaddr)) {
    Serial.println("OLED init failed");
    for (;;) delay(1000);
  }
  display.clearDisplay();
  display.display();
#endif
  pinMode(blueLedPin, OUTPUT);
  setBlueLed(false);
}

void updateDisplayUi() {
  unsigned long now = millis();
  static unsigned long lastSpin = 0;
  if (now - lastSpin >= 150) {
    spinnerFrame = (spinnerFrame + 1) & 0x07;
    lastSpin = now;
  }
  if (now - lastDisplayMs >= displayintervalms) {
    renderDisplay();
    lastDisplayMs = now;
  }
}
