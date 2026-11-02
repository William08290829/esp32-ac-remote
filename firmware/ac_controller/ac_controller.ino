/*
 * ac_controller.ino
 * Dual air-conditioner IR remote — ESP32 + Blynk + Adafruit IO
 *   HERAN     (remote RG10T(F)/BGEF) -> COOLIX 24-bit
 *   Panasonic (window unit)          -> PANASONIC_AC 27 bytes, model DKE
 *
 * Usage: before leaving home, place the board in the room you want to control
 * and pick the AC model from the app menu. The selection is stored in the
 * ESP32's NVS, so it survives power cycles.
 *
 * Sources (all verified against the IRremoteESP8266 source code):
 *   ir_Coolix.h    — field layout, kCoolixTempMap, kCoolixOff
 *   ir_Panasonic.* — getModel(), setRaw(); getRaw() calls fixChecksum()
 *
 * Libraries: Blynk (by Blynk), PubSubClient, IRremoteESP8266, DHT sensor library
 */

// ===================== Credentials (must come before every other #include) =====================
// All credentials live in secrets.h, which is NOT under version control.
// First-time setup: copy secrets.example.h to secrets.h and fill in your own values.
#include "secrets.h"

#define BLYNK_HEARTBEAT     20        // app shows "offline" within ~46 s of a disconnect
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <BlynkSimpleEsp32_SSL.h>
#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <ir_Panasonic.h>
#include <DHT.h>                  // DHT sensor library (Adafruit)

// ===================== Configuration =====================

// WIFI_SSID, WIFI_PASS, AIO_USERNAME and AIO_KEY are defined in secrets.h
#define AIO_SERVER    "io.adafruit.com"
#define AIO_PORT      8883
#define FEED_CMD      AIO_USERNAME "/feeds/ac-cmd"
#define FEED_STATE    AIO_USERNAME "/feeds/ac-state"
#define FEED_TEMP     AIO_USERNAME "/feeds/ac-temp"
#define FEED_HUM      AIO_USERNAME "/feeds/ac-hum"

const uint16_t IR_SEND_PIN     = 4;
const uint8_t  STATUS_LED      = 2;
const uint32_t MIN_INTERVAL_MS = 0UL;   // set to 300000 (5 min) for real use

const uint8_t  DHT_PIN = 27;           // DHT11 data pin; avoids strapping pins and the IR pin (GPIO 4)
// Sensor upload interval. 5 min -> ~17,000 Blynk messages/month (free quota: 100,000).
// Don't go much lower: every 1 min would use ~86,000/month, almost the whole quota.
const uint32_t SENSOR_PUBLISH_MS = 300000UL;

/*
 * Blynk virtual pins (must match the Datastreams in the Blynk Console)
 *   V0 Power        Integer 0-1    Switch
 *   V1 Temperature  Integer 17-30  Step H
 *   V2 Fan          Integer 0-3    Segmented Switch (0 Min, 1 Med, 2 Max, 3 Auto)
 *   V3 Send         Integer 0-1    Button (Push)
 *   V4 Status       String         Labeled Value
 *   V5 AC model     Integer 0-1    Menu (0 HERAN, 1 Panasonic)
 *   V6 Room temp    Double  0-50   Gauge / Labeled Value (unit °C)
 *   V7 Humidity     Double  0-100  Gauge / Labeled Value (unit %)
 */

// ===================== AC models =====================

const uint8_t MODEL_HERAN = 0;
const uint8_t MODEL_PANA  = 1;

const char* modelName(uint8_t m) { return m == MODEL_PANA ? "Panasonic" : "HERAN"; }

// ===================== HERAN: COOLIX constants =====================

const uint8_t MODE_COOL = 0b00;
const uint8_t MODE_AUTO = 0b10;

const uint8_t FAN_MAX   = 0b001;
const uint8_t FAN_MED   = 0b010;
const uint8_t FAN_MIN   = 0b100;
const uint8_t FAN_AUTO  = 0b101;
const uint8_t FAN_AUTO0 = 0b000;

const uint8_t TEMP_MIN = 17;           // temperature range shared by both units
const uint8_t TEMP_MAX = 30;
const uint8_t TEMP_MAP[14] = {
  0b0000, 0b0001, 0b0011, 0b0010, 0b0110, 0b0111, 0b0101,
  0b0100, 0b1100, 0b1101, 0b1001, 0b1000, 0b1010, 0b1011
};
const uint32_t COOLIX_OFF = 0xB27BE0UL;

// Map the UI fan index 0..3 to each protocol's own value
const uint8_t COOLIX_FAN[4] = { FAN_MIN, FAN_MED, FAN_MAX, FAN_AUTO };
const uint8_t PANA_FAN[4]   = { kPanasonicAcFanMin, kPanasonicAcFanMed,
                                kPanasonicAcFanMax, kPanasonicAcFanAuto };

// ===================== Panasonic: template captured from the real remote =====================
// State captured from the Panasonic remote: power on / cool / 24C / medium fan / auto swing.
// Verified with the library: checksum valid, getModel() = DKE.
// Every transmission starts from this template and only changes power, temperature and fan,
// so every other field stays identical to what the original remote sends.
const uint8_t PANA_BASE[kPanasonicAcStateLength] = {
  0x02, 0x20, 0xE0, 0x04, 0x00, 0x00, 0x00, 0x06, 0x02,
  0x20, 0xE0, 0x04, 0x00, 0x31, 0x30, 0x80, 0x5F, 0x0D,
  0x00, 0x0E, 0xE0, 0x00, 0x00, 0x01, 0x00, 0x00, 0x42
};

// ===================== Global objects and state =====================

IRsend           irsend(IR_SEND_PIN);
IRPanasonicAc    pana(IR_SEND_PIN);   // only used to build the state; transmission goes through irsend
WiFiClientSecure net;
PubSubClient     mqtt(net);
Preferences      prefs;
DHT              dht(DHT_PIN, DHT11);

char clientId[24];

uint8_t  acModel  = MODEL_HERAN;
uint8_t  curTemp  = 25;
uint8_t  fanIdx   = 0;                // 0 Min, 1 Med, 2 Max, 3 Auto
bool     curPower = false;

bool       pendingChanges = false;
const bool AUTO_SEND      = false;

uint32_t lastSendMs   = 0;
uint32_t lastReconnMs = 0;

float    roomTemp     = NAN;           // last successful reading
float    roomHum      = NAN;
uint32_t nextSensorMs = 3000;          // first reading 3 s after boot

const char* fanName(uint8_t idx) {
  static const char* names[4] = { "Min", "Med", "Max", "Auto" };
  return idx < 4 ? names[idx] : "?";
}

// ===================== Encoding =====================

uint32_t buildCoolix(uint8_t tempC, uint8_t mode, uint8_t fan) {
  if (tempC < TEMP_MIN) tempC = TEMP_MIN;
  if (tempC > TEMP_MAX) tempC = TEMP_MAX;
  uint8_t tcode = TEMP_MAP[tempC - TEMP_MIN];
  uint32_t v = 0;
  v |= (uint32_t)0b1011         << 20;
  v |= (uint32_t)0b010          << 16;
  v |= (uint32_t)(fan & 0x07)   << 13;
  v |= (uint32_t)0b11111        <<  8;
  v |= (uint32_t)(tcode & 0x0F) <<  4;
  v |= (uint32_t)(mode & 0x03)  <<  2;
  return v;
}

void buildPana(bool on, uint8_t tempC, uint8_t fIdx) {
  pana.setRaw(PANA_BASE);
  pana.setPower(on);
  pana.setMode(kPanasonicAcCool);
  pana.setTemp(tempC);
  pana.setFan(PANA_FAN[fIdx & 0x03]);
  // the checksum is recomputed by fixChecksum() inside getRaw()
}

// ===================== State publishing =====================

void formatState(char* buf, size_t n) {
  const char* tag = pendingChanges ? "PENDING " : "";
  if (curPower) snprintf(buf, n, "%s[%s] ON %dC fan:%s",
                         tag, modelName(acModel), curTemp, fanName(fanIdx));
  else          snprintf(buf, n, "%s[%s] OFF (%dC fan:%s)",
                         tag, modelName(acModel), curTemp, fanName(fanIdx));
}

void publishToMqtt() {
  if (!mqtt.connected()) return;
  char buf[80];
  formatState(buf, sizeof(buf));
  mqtt.publish(FEED_STATE, buf);
}

// Uses 5 Blynk messages per call. Only call it when the state actually changes.
void publishToBlynk() {
  if (!Blynk.connected()) return;
  char buf[80];
  formatState(buf, sizeof(buf));
  Blynk.virtualWrite(V0, curPower ? 1 : 0);
  Blynk.virtualWrite(V1, curTemp);
  Blynk.virtualWrite(V2, fanIdx);
  Blynk.virtualWrite(V4, buf);
  Blynk.virtualWrite(V5, acModel);
}

void publishState() {
  char buf[80];
  formatState(buf, sizeof(buf));
  Serial.print("State: "); Serial.println(buf);
  publishToMqtt();
  publishToBlynk();
}

// ===================== Temperature / humidity =====================

bool readSensor() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();      // both come from the same underlying read
  if (isnan(h) || isnan(t)) {           // the read disables interrupts; can fail while WiFi is busy
    Serial.println("!! Sensor read failed, retrying in 5 s");
    return false;
  }
  roomTemp = t;
  roomHum  = h;
  Serial.printf("Sensor: %.1f C  %.0f%%\n", roomTemp, roomHum);
  return true;
}

void publishSensorMqtt() {
  if (!mqtt.connected() || isnan(roomTemp)) return;
  char b[12];
  snprintf(b, sizeof(b), "%.1f", roomTemp); mqtt.publish(FEED_TEMP, b);
  snprintf(b, sizeof(b), "%.0f", roomHum);  mqtt.publish(FEED_HUM,  b);
}

// Uses 2 Blynk messages per call
void publishSensorBlynk() {
  if (!Blynk.connected() || isnan(roomTemp)) return;
  Blynk.virtualWrite(V6, roomTemp);
  Blynk.virtualWrite(V7, roomHum);
}

void publishSensor() { publishSensorMqtt(); publishSensorBlynk(); }

// Non-blocking schedule: wait SENSOR_PUBLISH_MS after a success, retry in 5 s after a failure
void sensorTask() {
  if ((int32_t)(millis() - nextSensorMs) < 0) return;
  if (readSensor()) {
    publishSensor();
    nextSensorMs = millis() + SENSOR_PUBLISH_MS;
  } else {
    nextSensorMs = millis() + 5000;
  }
}

// ===================== IR transmission =====================

void applyNow() {
  if (MIN_INTERVAL_MS && lastSendMs &&
      (millis() - lastSendMs) < MIN_INTERVAL_MS) {
    Serial.println("!! Blocked by minimum interval (compressor protection)");
    return;
  }

  digitalWrite(STATUS_LED, HIGH);
  if (acModel == MODEL_HERAN) {
    uint32_t code = curPower ? buildCoolix(curTemp, MODE_COOL, COOLIX_FAN[fanIdx])
                             : COOLIX_OFF;
    Serial.printf(">> [HERAN] send 0x%06X\n", code);
    irsend.sendCOOLIX(code, 24);
  } else {
    buildPana(curPower, curTemp, fanIdx);
    Serial.print(">> [Panasonic] "); Serial.println(pana.toString());
    irsend.sendPanasonicAC(pana.getRaw(), kPanasonicAcStateLength);
  }
  digitalWrite(STATUS_LED, LOW);

  lastSendMs     = millis();
  pendingChanges = false;
  publishState();
}

void stageChanged() {
  pendingChanges = true;
  if (AUTO_SEND) applyNow();
  else           publishState();
}

void setPower(bool on) { curPower = on; stageChanged(); }

void setTemp(int t) {
  if (t < TEMP_MIN || t > TEMP_MAX) {
    Serial.printf("   Temperature out of range %d-%d\n", TEMP_MIN, TEMP_MAX);
    return;
  }
  curTemp = t;
  stageChanged();
}

void setFanIdx(int idx) {
  if (idx < 0 || idx > 3) return;
  fanIdx = idx;
  stageChanged();
}

void cycleFan() { setFanIdx((fanIdx + 1) % 4); }

// Switch model: does NOT transmit anything, only changes the setting
void selectModel(int m) {
  if (m != MODEL_HERAN && m != MODEL_PANA) return;
  if (m != acModel) {
    acModel = m;
    prefs.putUChar("model", acModel);
    lastSendMs     = 0;        // different AC now, so restart the compressor-protection timer
    pendingChanges = true;     // this unit hasn't received the current settings yet
    Serial.printf("   Model -> %s\n", modelName(acModel));
  }
  publishState();
}

// ===================== Blynk events =====================

BLYNK_CONNECTED() {
  Serial.println("Blynk connected, syncing state to the app");
  publishToBlynk();
  publishSensorBlynk();                 // so the app isn't blank after a reconnect
}

BLYNK_WRITE(V0) { Serial.printf("\n<< Blynk power: %d\n", param.asInt()); setPower(param.asInt() == 1); }
BLYNK_WRITE(V1) { Serial.printf("\n<< Blynk temp: %d\n", param.asInt()); setTemp(param.asInt()); }
BLYNK_WRITE(V2) { Serial.printf("\n<< Blynk fan: %d\n", param.asInt()); setFanIdx(param.asInt()); }
BLYNK_WRITE(V5) { Serial.printf("\n<< Blynk model: %d\n", param.asInt()); selectModel(param.asInt()); }

BLYNK_WRITE(V3) {
  if (param.asInt() != 1) return;    // a Push button sends 0 on release; ignore it
  Serial.println("\n<< Blynk send");
  applyNow();
}

// ===================== Self-test =====================

void check(const char* name, bool ok) {
  Serial.printf("  %s  %s\n", ok ? "PASS" : "FAIL", name);
}

void selfTest() {
  Serial.println("=== Self-test ===");
  // HERAN: expected values come from captured remote signals and library constants
  check("HERAN 25C/cool/fan-min = 0xB29FC0",   buildCoolix(25, MODE_COOL, FAN_MIN)   == 0xB29FC0UL);
  check("HERAN 26C/cool/fan-min = 0xB29FD0",   buildCoolix(26, MODE_COOL, FAN_MIN)   == 0xB29FD0UL);
  check("HERAN 25C/auto/fan-auto0 = default",  buildCoolix(25, MODE_AUTO, FAN_AUTO0) == 0xB21FC8UL);
  // Panasonic: rebuilding the remote's own settings must match the capture byte for byte
  buildPana(true, 24, 1);
  check("Panasonic 24C/med rebuild == captured template", memcmp(pana.getRaw(), PANA_BASE, kPanasonicAcStateLength) == 0);
  check("Panasonic model == DKE",               pana.getModel() == kPanasonicDke);
  Serial.println("=== Self-test done ===");
}

// ===================== Networking =====================

void wifiConnect() {
  Serial.printf("Connecting to WiFi \"%s\" ", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint8_t tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries++ < 40) { delay(500); Serial.print("."); }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("  IP: ");    Serial.println(WiFi.localIP());
    Serial.print("  RSSI: ");  Serial.print(WiFi.RSSI()); Serial.println(" dBm");
  } else {
    Serial.println("  Connection failed, will retry automatically");
  }
}

void onMqttMessage(char* topic, byte* payload, unsigned int len) {
  if (len == 0 || len > 8) return;
  char msg[9];
  memcpy(msg, payload, len);
  msg[len] = '\0';

  Serial.println();
  Serial.printf("<< Adafruit: %s\n", msg);

  if      (!strcmp(msg, "1") || !strcasecmp(msg, "ON"))  setPower(true);
  else if (!strcmp(msg, "0") || !strcasecmp(msg, "OFF")) setPower(false);
  else if (!strcasecmp(msg, "GO"))                       applyNow();
  else if (!strcmp(msg, "UP"))                           setTemp(curTemp + 1);
  else if (!strcmp(msg, "DN"))                           setTemp(curTemp - 1);
  else if ((msg[0] == 'M' || msg[0] == 'm') && isdigit(msg[1])) selectModel(msg[1] - '0');
  else if (msg[0] == 'T' || msg[0] == 't')               setTemp(atoi(msg + 1));
  else if (msg[0] == 'F' || msg[0] == 'f')               cycleFan();
  else if (isdigit(msg[0]))                              setTemp(atoi(msg));
  else Serial.println("   (unrecognized, ignored)");
}

void mqttReconnect() {
  if (millis() - lastReconnMs < 5000) return;
  lastReconnMs = millis();
  Serial.print("Connecting MQTT... ");
  if (mqtt.connect(clientId, AIO_USERNAME, AIO_KEY)) {
    Serial.println("OK");
    mqtt.subscribe(FEED_CMD);
    Serial.printf("Subscribed to %s\n", FEED_CMD);
    publishToMqtt();
    publishSensorMqtt();
  } else {
    Serial.printf("failed, rc=%d\n", mqtt.state());
  }
}

// ===================== Serial test commands =====================

void printHelp() {
  Serial.println("Serial: 1/0=power +/-=temp f=fan m=model g=send h=read sensor r=Panasonic diag s=status t=self-test ?=help");
}

void printStatus() {
  char buf[80];
  formatState(buf, sizeof(buf));
  Serial.println(buf);
}

void handleSerial() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == '\n' || c == '\r') return;
  Serial.println();
  switch (c) {
    case '1': Serial.println("[set] power on");     setPower(true);       break;
    case '0': Serial.println("[set] power off");    setPower(false);      break;
    case 'g': Serial.println("[cmd] send");         applyNow();           break;
    case '+': Serial.println("[set] temp +1");      setTemp(curTemp + 1); break;
    case '-': Serial.println("[set] temp -1");      setTemp(curTemp - 1); break;
    case 'f': Serial.println("[set] cycle fan");    cycleFan();           break;
    case 'm': Serial.println("[set] switch model"); selectModel(acModel == MODEL_HERAN ? MODEL_PANA : MODEL_HERAN); break;
    case 's': Serial.println("[cmd] status");       printStatus();        break;
    case 'h': Serial.println("[cmd] read sensor");  if (readSensor()) publishSensor(); break;   // uses 2 Blynk messages
    case 't': Serial.println("[cmd] self-test");    selfTest();           break;
    case 'r':   // diagnostic: send the captured Panasonic 27 bytes untouched (24C / med fan / on)
      Serial.println(">> [diag] sending captured Panasonic template");
      digitalWrite(STATUS_LED, HIGH);
      irsend.sendPanasonicAC(PANA_BASE, kPanasonicAcStateLength);
      digitalWrite(STATUS_LED, LOW);
      break;
    case '?': printHelp();     break;
    default:  Serial.printf("[cmd] unrecognized: %c\n", c); break;
  }
}

// ===================== Main =====================

void setup() {
  pinMode(STATUS_LED, OUTPUT);
  digitalWrite(STATUS_LED, LOW);

  Serial.begin(115200);
  delay(1000);
  Serial.println();
  Serial.println("=== AC controller (HERAN + Panasonic) ===");

  irsend.begin();
  dht.begin();

  // Restore the last selected model
  prefs.begin("ac", false);
  acModel = prefs.getUChar("model", MODEL_HERAN);
  if (acModel > MODEL_PANA) acModel = MODEL_HERAN;
  Serial.printf("Current model: %s\n", modelName(acModel));

  selfTest();

  snprintf(clientId, sizeof(clientId), "esp32-ac-%06X",
           (uint32_t)(ESP.getEfuseMac() & 0xFFFFFF));
  Serial.printf("Client ID: %s\n", clientId);

  wifiConnect();

  net.setInsecure();
  mqtt.setServer(AIO_SERVER, AIO_PORT);
  mqtt.setCallback(onMqttMessage);
  mqtt.setBufferSize(512);
  mqtt.setKeepAlive(30);

  Blynk.config(BLYNK_AUTH_TOKEN);
  Blynk.connect();

  printHelp();
  printStatus();
}

void loop() {
  sensorTask();
  if (WiFi.status() != WL_CONNECTED) { delay(500); return; }
  Blynk.run();
  if (!mqtt.connected()) mqttReconnect();
  else                   mqtt.loop();
  handleSerial();
}
