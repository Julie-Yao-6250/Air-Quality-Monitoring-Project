#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <Adafruit_STCC4.h>  // status-bit constants; I/O below uses timed raw commands
#include <Adafruit_BMP280.h>
#include <Adafruit_SSD1306.h>
#include <esp_timer.h>
#include <esp_efuse.h>
#include <esp_efuse_table.h>
#include <esp_flash_encrypt.h>
#include <time.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "broker_ca.h"
#include "boot_provision.h"
#include "project_config.h"

using namespace Project;

Adafruit_BMP280 bmp(&Wire);
Adafruit_SSD1306 oled(128, 64, &SPI, OLED_DC, OLED_RST, OLED_CS);
WiFiClientSecure tls;
PubSubClient mqtt(tls);
Credentials creds{};
BootProvision provisioning;
bool configured = false, airStarted = false, bmpStarted = false, displayReady = false;
uint8_t hotSamples = 0, highCo2Samples = 0, airReadFailures = 0, warmSamples = 0, stuffySamples = 0;
uint32_t airStartedAt = 0;
bool alarmActive = false, noticeActive = false;
uint32_t seq = 0;
bool lastPublishOk = false;
uint32_t lastPublishAt = 0;

struct Sample {
  uint16_t co2 = 0, flags = 0;
  float temperature = NAN, humidity = NAN, pressure = NAN, bmpTemp = NAN;
  bool airRead = false, airValid = false, bmpValid = false;
} sample;

float temperatureValue() {
  return sample.airValid ? sample.temperature : sample.bmpValid ? sample.bmpTemp : NAN;
}

// Status bits that make an STCC4 sample unusable. Debug bits (0x000E) are ignored.
constexpr uint16_t STCC4_BAD_FLAGS = STCC4_STATUS_VOLTAGE_ERROR | STCC4_STATUS_SHT_NOT_CONNECTED |
                                     STCC4_STATUS_MEMORY_ERROR_MASK | STCC4_STATUS_TESTING_MODE;
constexpr uint32_t STCC4_WARMUP_MS = 10000;  // first readings after start can be 0 ppm

const char* temperatureSource() {
  return sample.airValid ? "sht41" : sample.bmpValid ? "bmp280" : "unavailable";
}

// Non-blocking buzzer: queue short beeps, played from loop().
uint8_t beepsQueued = 0;
uint32_t nextBeepAt = 0, lastAlarmBeepAt = 0;
void queueBeeps(uint8_t count) { if (count > beepsQueued) beepsQueued = count; }
void updateBuzzer() {
  if (alarmActive && ALARM_REPEAT_MS && millis() - lastAlarmBeepAt >= ALARM_REPEAT_MS) {
    lastAlarmBeepAt = millis();
    queueBeeps(3);
  }
  if (beepsQueued && (int32_t)(millis() - nextBeepAt) >= 0) {
    tone(BUZZER_PIN, BUZZER_HZ, 120);
    --beepsQueued;
    nextBeepAt = millis() + 250;
  }
}

const char* ventilationState() {
  if (alarmActive) return "ventilate";
  if (noticeActive) return "warning";
  return sample.airValid ? "normal" : "unknown";
}

void scanI2CBus() {
  Serial.printf("[I2C] SDA=D%d idle=%d SCL=D%d idle=%d at 100 kHz\n",
                SDA_PIN, digitalRead(SDA_PIN), SCL_PIN, digitalRead(SCL_PIN));
  uint8_t found = 0;
  for (uint8_t address = 1; address < 127; ++address) {
    Wire.beginTransmission(address);
    const uint8_t result = Wire.endTransmission();
    if (result == 0) { Serial.printf("[I2C] ACK 0x%02X\n", address); ++found; }
    else if (result != 2) Serial.printf("[I2C] 0x%02X bus error=%u\n", address, result);
  }
  Serial.printf("[I2C] scan complete: %u device(s). STCC4 should ACK 0x64 or 0x65.\n", found);
}

uint8_t airAddress = 0x64;

uint8_t sensirionCrc(const uint8_t* data) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < 2; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = crc & 0x80 ? (crc << 1) ^ 0x31 : crc << 1;
  }
  return crc;
}

// The STCC4 needs ~1 ms between the read_measurement command and the read.
// The library uses a repeated start with no gap, which the sensor NACKs on ESP32.
bool readAirMeasurement(uint16_t* co2, float* temperature, float* humidity, uint16_t* flags) {
  Wire.beginTransmission(airAddress);
  Wire.write(0xEC);
  Wire.write(0x05);
  if (Wire.endTransmission(true) != 0) return false;
  delay(2);
  uint8_t data[12];
  if (Wire.requestFrom(airAddress, (uint8_t)sizeof(data)) != sizeof(data)) return false;
  for (uint8_t& b : data) b = Wire.read();
  for (int i = 0; i < 12; i += 3)
    if (sensirionCrc(&data[i]) != data[i + 2]) return false;
  *co2 = (int16_t)((data[0] << 8) | data[1]) < 0 ? 0 : (data[0] << 8) | data[1];
  *temperature = ((data[3] << 8) | data[4]) * 175.0f / 65535.0f - 45.0f;
  *humidity = ((data[6] << 8) | data[7]) * 125.0f / 65535.0f - 6.0f;
  *flags = (data[9] << 8) | data[10];
  return true;
}

uint8_t airCommand(uint16_t command) {
  Wire.beginTransmission(airAddress);
  Wire.write(command >> 8);
  Wire.write(command & 0xFF);
  return Wire.endTransmission();
}

// Latest STCC4 reading, polled once per second (the sensor's measurement interval).
struct AirReading {
  uint16_t co2 = 0, flags = 0;
  float temperature = NAN, humidity = NAN;
  uint32_t at = 0;
  bool ok = false;
} latestAir;

// Single-shot mode: continuous mode stopped returning data on this board once
// Wi-Fi was active, while single-shot reads kept working. Trigger, then read 600 ms later.
constexpr uint32_t AIR_PERIOD_MS = 2500, AIR_CONVERSION_MS = 600;

void pollAirSensor() {
  if (!airStarted) return;
  static bool pending = false;
  static uint32_t triggeredAt = 0;
  if (!pending) {
    if (millis() - triggeredAt < AIR_PERIOD_MS) return;
    triggeredAt = millis();
    pending = airCommand(0x219D) == 0;  // measure_single_shot
    if (!pending && ++airReadFailures >= 3) {
      Serial.println("[STCC4] single-shot command failed 3 times; restarting sensor");
      airStarted = false;
    }
    return;
  }
  if (millis() - triggeredAt < AIR_CONVERSION_MS) return;
  pending = false;
  AirReading r;
  r.ok = readAirMeasurement(&r.co2, &r.temperature, &r.humidity, &r.flags);
  if (!r.ok) {
    if (++airReadFailures >= 3) {
      Serial.println("[STCC4] 3 failed reads in a row; restarting sensor");
      airStarted = false;
    }
    return;
  }
  airReadFailures = 0;
  r.at = millis();
  latestAir = r;
}

bool startAirSensor() {
  for (uint8_t address : {0x64, 0x65}) {
    Wire.beginTransmission(address);
    const uint8_t result = Wire.endTransmission();
    if (result != 0) {
      Serial.printf("[STCC4] 0x%02X probe=%u (%s)\n", address, result,
                    result == 2 ? "address NACK" : "bus error");
      continue;
    }
    Serial.printf("[STCC4] responds at 0x%02X\n", address);
    airAddress = address;
    // Wake (0x00, ACK not required), stop any running measurement, check the ID, then start.
    Wire.beginTransmission(address); Wire.write(0x00); Wire.endTransmission();
    delay(10);
    airCommand(0x3F86);  // stop_continuous_measurement
    delay(1300);
    uint8_t id[18];
    const bool idOk = airCommand(0x365B) == 0 && (delay(2), Wire.requestFrom(address, (uint8_t)18) == 18);
    for (uint8_t& b : id) b = idOk ? Wire.read() : 0;
    const uint32_t productId = (uint32_t)id[0] << 24 | (uint32_t)id[1] << 16 | id[3] << 8 | id[4];
    Serial.printf("[STCC4] product id 0x%08lX%s (SHT41 is read through the STCC4 secondary bus)\n",
                  (unsigned long)productId, productId == STCC4_PRODUCT_ID ? "" : " UNEXPECTED");
    if (productId != STCC4_PRODUCT_ID) return false;
    const bool started = true;  // measurements are triggered by pollAirSensor()
    Serial.println("[STCC4] ready; single-shot measurement every 2.5 s");
    if (started) { airStartedAt = millis(); airReadFailures = 0; }
    return started;
  }
  Serial.println("[STCC4] no response at 0x64 or 0x65; BMP and OLED remain active.");
  return false;
}

void takeSample() {
  sample = Sample{};
  if (!airStarted) airStarted = startAirSensor();
  else {
    sample.airRead = latestAir.ok && millis() - latestAir.at <= 6000;
    if (sample.airRead) {
      sample.co2 = latestAir.co2;
      sample.temperature = latestAir.temperature;
      sample.humidity = latestAir.humidity;
      sample.flags = latestAir.flags;
    }
    if (sample.airRead && (sample.flags & STCC4_STATUS_SHT_NOT_CONNECTED))
      Serial.println("[STCC4] status: SHT41 not connected on the secondary bus");
    const bool warmedUp = millis() - airStartedAt >= STCC4_WARMUP_MS;
    sample.airValid = sample.airRead && warmedUp && (sample.flags & STCC4_BAD_FLAGS) == 0 &&
                      sample.co2 > 0 && sample.co2 <= 40000 &&
                      isfinite(sample.temperature) && sample.temperature > -40 && sample.temperature < 85 &&
                      isfinite(sample.humidity) && sample.humidity >= 0 && sample.humidity <= 100;
  }
  if (!bmpStarted) bmpStarted = bmp.begin(0x76);
  if (bmpStarted) {
    Wire.beginTransmission(0x76);
    if (Wire.endTransmission() == 0) {
      sample.bmpTemp = bmp.readTemperature();
      sample.pressure = bmp.readPressure() / 100.0f;
      sample.bmpValid = isfinite(sample.bmpTemp) && isfinite(sample.pressure) &&
                        sample.pressure >= 300 && sample.pressure <= 1100 &&
                        sample.bmpTemp >= -40 && sample.bmpTemp <= 85;
    }
    if (!sample.bmpValid) bmpStarted = false;
  }
  auto countHigh = [](uint8_t count, bool high) -> uint8_t {
    if (!high) return 0;
    return count < SAMPLES_TO_WARN ? count + 1 : count;
  };
  highCo2Samples = countHigh(highCo2Samples, sample.airValid && sample.co2 >= CO2_WARN_PPM);
  hotSamples = countHigh(hotSamples, isfinite(temperatureValue()) && temperatureValue() >= TEMP_WARN_C);
  stuffySamples = countHigh(stuffySamples, sample.airValid && sample.co2 >= CO2_NOTICE_PPM);
  warmSamples = countHigh(warmSamples, isfinite(temperatureValue()) && temperatureValue() >= TEMP_NOTICE_C);
  const bool warn = highCo2Samples >= SAMPLES_TO_WARN || hotSamples >= SAMPLES_TO_WARN;
  const bool notice = !warn && (stuffySamples >= SAMPLES_TO_WARN || warmSamples >= SAMPLES_TO_WARN);
  if (warn && !alarmActive) { queueBeeps(3); lastAlarmBeepAt = millis(); }  // alarm: 3 beeps, repeats
  else if (notice && !noticeActive && !alarmActive) queueBeeps(1);         // warning: one chirp
  alarmActive = warn;
  noticeActive = notice;

  char co2[12] = "--", temp[16] = "--", rh[16] = "--";
  char pressure[16] = "--", bmpTemp[16] = "--";
  if (sample.airValid) {
    snprintf(co2, sizeof(co2), "%u", sample.co2);

    snprintf(rh, sizeof(rh), "%.1f", sample.humidity);
  }
  if (sample.bmpValid) {
    snprintf(pressure, sizeof(pressure), "%.1f", sample.pressure);
    snprintf(bmpTemp, sizeof(bmpTemp), "%.1f", sample.bmpTemp);
  }
  if (isfinite(temperatureValue())) snprintf(temp, sizeof(temp), "%.1f", temperatureValue());
  Serial.printf("[SAMPLE %lus] CO2=%s ppm T=%s C RH=%s %% P=%s hPa BMP_T=%s C "
                "temp_source=%s air_read=%d flags=0x%04X bmp_ok=%d state=%s WiFi=%s MQTT=%s\n",
                (unsigned long)(millis() / 1000), co2, temp, rh, pressure, bmpTemp,
                temperatureSource(), sample.airRead, sample.flags, sample.bmpValid, ventilationState(),
                WiFi.status() == WL_CONNECTED ? "up" : "down",
                mqtt.connected() ? "up" : "down");
}

// LEDs: red = alarm; yellow blinking = early warning (800-1000 ppm or 27-30 C);
// yellow solid = sensor/network fault; green = all good.
void updateLeds() {
  const bool mqttUp = WiFi.status() == WL_CONNECTED && mqtt.connected();
  const bool red = alarmActive;
  const bool healthy = sample.airValid && sample.bmpValid && mqttUp && lastPublishOk;
  const bool blinkOn = (millis() / 500) % 2 == 0;
  const bool yellow = !red && (!healthy || (noticeActive && blinkOn));
  digitalWrite(LED_RED, red ? HIGH : LOW);
  digitalWrite(LED_YELLOW, yellow ? HIGH : LOW);
  digitalWrite(LED_GREEN, !red && healthy && !noticeActive ? HIGH : LOW);
}

void updateIndicators() {
  const bool wifiUp = WiFi.status() == WL_CONNECTED;
  const bool mqttUp = wifiUp && mqtt.connected();
  if (!displayReady) return;

  oled.clearDisplay();
  oled.setCursor(0, 0);
  oled.println("T28 WORKSHOP AIR");
  if (sample.airValid) oled.printf("CO2: %u ppm\n", sample.co2);
  else oled.println("CO2: --");
  if (isfinite(temperatureValue())) {
    oled.printf("Temp: %.1f C %s\n", temperatureValue(), sample.airValid ? "SHT" : "BMP");
  } else oled.println("Temp: --");
  if (sample.airValid) oled.printf("Humidity: %.1f %%\n", sample.humidity);
  else oled.println("Humidity: --");
  if (sample.bmpValid) oled.printf("Pressure: %.1f hPa\n", sample.pressure);
  else oled.println("Pressure: --");
  oled.printf("Air: %s\n", ventilationState());
  if (!configured) oled.println("WiFi: USB setup");
  else if (wifiUp) oled.printf("WiFi: OK %d dBm\n", (int)WiFi.RSSI());
  else oled.println("WiFi: connecting");
  const char* tx = !lastPublishAt ? "--" : lastPublishOk ? "OK" : "FAIL";
  oled.printf("MQ:%s TX:%s #%lu", mqttUp ? "UP" : "DN", tx, (unsigned long)seq);
  oled.display();
}

void maintainNetwork() {
  if (!configured || provisioning.editing()) return;
  static bool wasOnline = false;
  const bool online = WiFi.status() == WL_CONNECTED;
  if (online != wasOnline) {
    Serial.println(online ? "Wi-Fi connected; synchronizing time for TLS." : "Wi-Fi disconnected.");
    wasOnline = online;
  }
  if (!online) {
    static uint32_t lastWifiLog = 0;
    if (millis() - lastWifiLog >= 5000) {
      lastWifiLog = millis();
      Serial.printf("[WiFi] not connected (status %d). At reset, type PROVISION within 8 s to recheck settings.\n",
                    (int)WiFi.status());
    }
    return;
  }
  if (mqtt.connected()) { mqtt.loop(); return; }
  // Wait for network time before verifying the broker certificate's validity window.
  if (time(nullptr) < 1704067200) {
    static uint32_t lastTimeLog = 0;
    if (millis() - lastTimeLog >= 5000) {
      lastTimeLog = millis();
      Serial.println("[TLS] waiting for network time; check NTP access.");
    }
    return;
  }
  static uint32_t lastTry = 0, retryMs = 1000;
  if (millis() - lastTry < retryMs) return;
  if (mqtt.connect(DEVICE_ID, creds.user, creds.mqttPassword, STATUS_TOPIC, 1, true, "offline")) {
    if (mqtt.publish(STATUS_TOPIC, "online", true)) {
      retryMs = 1000;
      Serial.println("MQTT connected over TLS");
    } else {
      tls.stop();  // Let the broker publish the Will after a failed status write.
    }
  } else {
    Serial.printf("MQTT connect failed (state %d; 4/5 indicates login or permission failure)\n", mqtt.state());
    char err[128]{};
    const int tlsError = tls.lastError(err, sizeof(err));
    if (tlsError) Serial.printf("TLS error %d: %s\n", tlsError, err);
    retryMs = retryMs < 16000 ? retryMs * 2 : 30000;
  }
  lastTry = millis();
}

void publishSample() {
  ++seq;  // Count scheduled messages, including gaps while offline.
  lastPublishAt = millis();
  lastPublishOk = false;
  if (!mqtt.connected()) { Serial.printf("[TX #%lu] skipped: MQTT offline\n", (unsigned long)seq); return; }
  char co2[12] = "null", temp[16] = "null", rh[16] = "null", flags[12] = "null";
  char pressure[16] = "null", bmpTemp[16] = "null";
  if (sample.airRead) snprintf(flags, sizeof(flags), "%u", sample.flags);
  if (sample.airValid) {
    snprintf(co2, sizeof(co2), "%u", sample.co2);

    snprintf(rh, sizeof(rh), "%.2f", sample.humidity);
  }
  if (sample.bmpValid) {
    snprintf(pressure, sizeof(pressure), "%.2f", sample.pressure);
    snprintf(bmpTemp, sizeof(bmpTemp), "%.2f", sample.bmpTemp);
  }
  if (isfinite(temperatureValue())) snprintf(temp, sizeof(temp), "%.2f", temperatureValue());
  char msg[512];
  int n = snprintf(msg, sizeof(msg),
    "{\"schema_version\":1,\"device_id\":\"%s\",\"seq\":%lu,\"uptime_s\":%llu,"
    "\"measurements\":{\"co2_ppm\":%s,\"temperature_c\":%s,\"humidity_pct\":%s,"
    "\"pressure_hpa\":%s,\"bmp280_temp_c\":%s},"
    "\"sensor_status\":{\"stcc4_read_ok\":%s,\"stcc4_valid\":%s,\"stcc4_status_flags\":%s,\"bmp280_read_ok\":%s,\"temperature_source\":\"%s\"},"
    "\"network\":{\"rssi_dbm\":%d},\"ventilation\":{\"state\":\"%s\",\"alert\":%s}}",
    DEVICE_ID, (unsigned long)seq, (unsigned long long)(esp_timer_get_time() / 1000000),
    co2, temp, rh, pressure, bmpTemp, sample.airRead ? "true" : "false",
    sample.airValid ? "true" : "false", flags,
    sample.bmpValid ? "true" : "false", temperatureSource(), (int)WiFi.RSSI(), ventilationState(),
    alarmActive ? "true" : sample.airValid ? "false" : "null");
  const bool sent = n > 0 && n < (int)sizeof(msg) && mqtt.publish(TELEMETRY, msg, false);
  lastPublishOk = sent;
  Serial.printf("[TX #%lu] topic=%s bytes=%d local_write=%s\n",
                (unsigned long)seq, TELEMETRY, n, sent ? "ok" : "failed");
  if (n > 0 && n < (int)sizeof(msg)) Serial.println(msg);
}

void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);
  Serial.begin(115200);
  for (int pin : {LED_RED, LED_YELLOW, LED_GREEN}) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  digitalWrite(LED_YELLOW, HIGH);
  pinMode(32, INPUT_PULLUP);  // Lab BUTTON_1, held to GND during reset.
  delay(20);
  const bool maintenanceBoot = digitalRead(32) == LOW;
  Serial.printf("T28 ESP32 boot flags: ABS_DONE_0=%d ABS_DONE_1=%d flash_encryption=%d\n",
                esp_efuse_read_field_bit(ESP_EFUSE_ABS_DONE_0),
                esp_efuse_read_field_bit(ESP_EFUSE_ABS_DONE_1),
                esp_flash_encryption_enabled());
  Wire.begin(SDA_PIN, SCL_PIN, 100000);
  Wire.setTimeOut(200);  // STCC4 may hold the bus briefly while a measurement completes
  SPI.begin(OLED_CLK, -1, OLED_MOSI, OLED_CS);
  displayReady = oled.begin(SSD1306_SWITCHCAPVCC, 0, true, false);
  if (displayReady) {
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.clearDisplay();
    oled.setCursor(0, 0);
    oled.println("T28 Workshop");
    oled.println("Starting sensors...");
    oled.display();
  }
  scanI2CBus();
  airStarted = startAirSensor();
  configured = loadCredentials(creds);
  if (!configured || maintenanceBoot) provisioning.open();
  else {
    Serial.println("USB setup: press Enter or type PROVISION within 8 s; otherwise use saved settings.");
    provisioning.open(8000);
  }
  if (!configured) return;
  tls.setCACert(BROKER_CA);
  tls.setHandshakeTimeout(4);
  mqtt.setServer(creds.host, BROKER_PORT);
  mqtt.setSocketTimeout(3);
  if (!mqtt.setBufferSize(640)) { configured = false; Serial.println("MQTT buffer unavailable"); return; }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  Serial.println("Wi-Fi: connecting with saved settings.");
  WiFi.begin(creds.ssid, creds.wifiPassword);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
}

void loop() {
  if (provisioning.poll()) {
    if (mqtt.connected()) {
      mqtt.publish(STATUS_TOPIC, "offline", true);
      mqtt.disconnect();
    }
    Serial.flush();
    ESP.restart();
  }
  static bool setupPaused = false;
  if (provisioning.editing()) {
    if (!setupPaused) {
      if (mqtt.connected()) {
        mqtt.publish(STATUS_TOPIC, "offline", true);
        mqtt.disconnect();
      }
      tls.stop();
      digitalWrite(LED_RED, LOW);
      digitalWrite(LED_GREEN, LOW);
      digitalWrite(LED_YELLOW, HIGH);
      if (displayReady) {
        oled.clearDisplay();
        oled.setCursor(0, 0);
        oled.println("T28 USB SETUP");
        oled.println("Use Serial Monitor");
        oled.println("Readings paused");
        oled.display();
      }
      setupPaused = true;
    }
    delay(3);
    return;
  }
  static uint32_t lastSample = 0, lastPublish = 0, lastAirPoll = 0;
  const uint32_t now = millis();
  if (now - lastAirPoll >= 50) { lastAirPoll = now; pollAirSensor(); }
  if (now - lastSample >= SAMPLE_MS) { lastSample = now; takeSample(); }
  if (now - lastPublish >= PUBLISH_MS) { lastPublish = now; publishSample(); }
  maintainNetwork();
  updateBuzzer();
  static uint32_t lastLeds = 0;
  if (millis() - lastLeds >= 100) { lastLeds = millis(); updateLeds(); }
  static uint32_t lastDraw = 0;
  if (millis() - lastDraw >= 1000) {
    lastDraw = millis();
    updateIndicators();
  }
  delay(3);
}
