#pragma once

#include <Arduino.h>

namespace Project {
constexpr int SDA_PIN = 21, SCL_PIN = 22;
constexpr int OLED_CLK = 18, OLED_MOSI = 23, OLED_CS = 5, OLED_DC = 16, OLED_RST = 17;
constexpr int BUZZER_PIN = 27;
constexpr int LED_RED = 2, LED_YELLOW = 4, LED_GREEN = 15;
constexpr uint16_t BROKER_PORT = 8883;
constexpr char DEVICE_ID[] = "T28-main";
constexpr char TELEMETRY[] = "iot/T28/project/telemetry";
constexpr char STATUS_TOPIC[] = "iot/T28/project/status";
constexpr uint32_t SAMPLE_MS = 5000, PUBLISH_MS = 30000;
// Demonstration thresholds for this ventilation monitor.
constexpr uint16_t CO2_WARN_PPM = 1000;
constexpr float TEMP_WARN_C = 30.0f;
constexpr uint8_t SAMPLES_TO_WARN = 3;
// Early-warning band (yellow LED blinking + one chirp), same 3-sample rule.
constexpr uint16_t CO2_NOTICE_PPM = 800;
constexpr float TEMP_NOTICE_C = 27.0f;
// Buzzer: alarm beeps 3 times on entry and repeats every ALARM_REPEAT_MS while active (0 = once only).
constexpr uint32_t ALARM_REPEAT_MS = 15000;
constexpr uint16_t BUZZER_HZ = 2000;
}
