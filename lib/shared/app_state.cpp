#include "app_state.h"
#ifdef ESP32
  #include <ESPAsyncWebServer.h>
#endif

#ifndef BUILD_VERSION
  #define BUILD_VERSION "dev"
#endif
const char* buildVersion = BUILD_VERSION;

#ifdef DISPLAY_72X40
U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, i2cscl, i2csda);
#else
Adafruit_SSD1306 display(128, 64, &Wire, -1);
#endif
WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);

#ifdef SHARED_LIB_USE_ONEWIRE
OneWire oneWire(oneWirePin);
DallasTemperature ds(&oneWire);
DeviceAddress sensorAddresses[maxsensors];
float sensorTempsC[maxsensors];
bool sensorPresent[maxsensors];
char sensorNames[maxsensors][sensornamelen];
uint8_t sensorCount = 0;
bool sensorNetworkDetected = false;
bool useFakeSensors = false;
bool everHadPhysicalSensors = false;
SensorNameRecord sensorNameRecords[maxsensors];
uint8_t sensorNameRecordCount = 0;
unsigned long lastSensorHeartbeatMs    = 0;
unsigned long lastSensorSampleMs       = 0;
unsigned long lastSensorRescanMs       = 0;
uint8_t displayStartSensor = 0;
volatile bool webRequestSensorScan   = false;
#endif

WebServerType webServer(80);
WebServerType* metricsServer = nullptr;

bool shouldSaveConfig = false;
bool portalActive = false;
bool mqttOnlinePublished = false;
bool timeConfigured = false;

unsigned long lastAggregateHeartbeatMs = 0;
unsigned long lastDisplayMs            = 0;
unsigned long lastMqttAttemptMs        = 0;
unsigned long lastTrafficAnimMs        = 0;
unsigned long statusMsgUntilMs         = 0;
unsigned long bootMillis               = 0;
unsigned long mqttPublishCount         = 0;
unsigned long metricsScrapeCount       = 0;
uint32_t wdtResetCount                 = 0;

int lastRssi = 0;
bool mqttTrafficActive = false;
uint8_t spinnerFrame = 0;
String lastRxType;
String lastStatusMsg;
String lastRxRaw;

#ifdef SHARED_LIB_USE_WATER_PROBE
unsigned long lastWaterHeartbeatMs     = 0;
unsigned long lastWaterSampleMs        = 0;
uint16_t waterAdcRaw = 0;
float waterVoltage = 0.0f;
uint16_t waterAdcLast = 0;
float waterVoltageLast = 0.0f;
uint8_t waterLevelIndex = 0;
bool waterValid = false;
bool waterProbePresent = false;
bool waterProbing = false;
volatile bool webRequestWaterSample  = false;
#endif

bool startupDisplayActive = false;
unsigned long startupDisplayUntilMs = 0;

String webConsoleCommandPending      = "";
