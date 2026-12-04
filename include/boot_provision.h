#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include "credentials.h"

// Setup remains local to USB. Saved credentials are replaced after all fields are complete.
class BootProvision {
 public:
  void open(uint32_t windowMs = 0) {
    entryWindow = windowMs;
    openedAt = millis();
    step = Start;
    showPrompt();
  }

  bool editing() const { return step != Closed && step != Start; }

  bool poll() {
    if (step == Closed) return false;
    if (step == Start && entryWindow && millis() - openedAt >= entryWindow) {
      step = Closed;
      Serial.println("USB setup window closed; using saved settings.");
      return false;
    }
    if (step == WifiCheck) {
      checkWiFi();
      return false;
    }
    if (step == Start && millis() - lastPrompt >= 8000) showPrompt();
    while (Serial.available()) {
      const int c = Serial.read();
      if (c == '\r') continue;
      if (c == 8 || c == 127) {
        if (used) {
          --used;
          if (!secretField()) Serial.print("\b \b");
        }
        continue;
      }
      if (c != '\n') {
        if (c < 32 || used == sizeof(line) - 1) badLine = true;
        else {
          line[used++] = static_cast<char>(c);
          if (!secretField()) Serial.write(static_cast<uint8_t>(c));
        }
        continue;
      }
      Serial.println();
      line[used] = '\0';
      const bool saved = !badLine && acceptLine();
      if (badLine) Serial.println("Invalid or overlong line. Re-enter this field.");
      memset(line, 0, sizeof(line));
      used = 0;
      badLine = false;
      if (saved) return true;
      showPrompt();
      return false;  // Give the runtime a turn before accepting the next field.
    }
    return false;
  }

 private:
  enum Step { Closed, Start, Ssid, WifiPass, Host, User, MqttPass, WifiCheck };
  Step step = Closed;
  Credentials candidate{};
  char line[280]{};
  size_t used = 0;
  bool badLine = false;
  uint32_t lastPrompt = 0, openedAt = 0, entryWindow = 0, wifiStartedAt = 0;

  bool secretField() const { return step == WifiPass || step == MqttPass; }

  void showPrompt() {
    if (step == WifiCheck) return;
    static const char* const labels[] = {"", "T28 USB setup: press Enter or type PROVISION.",
      "Wi-Fi SSID:", "Wi-Fi password (hidden; empty for an open network):",
      "MQTT broker hostname or mqtts://hostname:8883:", "MQTT username:", "MQTT password (hidden):"};
    Serial.println(labels[step]);
    lastPrompt = millis();
  }

  void checkWiFi() {
    const uint32_t elapsed = millis() - wifiStartedAt;
    const wl_status_t status = WiFi.status();
    if (status == WL_CONNECTED) {
      Serial.printf("Wi-Fi CONNECTED: IP %s, RSSI %d dBm\n",
                    WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
      step = Host;
      showPrompt();
    } else if (elapsed >= 20000) {
      Serial.printf("Wi-Fi FAILED after 20 s (status %d). "
                    "Check 2.4 GHz SSID, password and hotspot visibility. Re-enter Wi-Fi.\n", (int)status);
      WiFi.disconnect(false, false);
      step = Ssid;
      showPrompt();
    } else if (millis() - lastPrompt >= 1000) {
      Serial.printf("Wi-Fi connecting: %lu/20 s (status %d)\n",
                    (unsigned long)(elapsed / 1000), (int)status);
      lastPrompt = millis();
    }
  }

  template <size_t N>
  bool store(char (&field)[N], bool optional = false) {
    if ((!optional && !used) || used >= N) return false;
    memcpy(field, line, used + 1);
    return true;
  }

  bool acceptLine() {
    switch (step) {
      case Start:
        if (!used || !strcasecmp(line, "PROVISION")) step = Ssid;
        break;
      case Ssid:
        if (store(candidate.ssid)) step = WifiPass;
        break;
      case WifiPass:
        if (store(candidate.wifiPassword, true)) {
          WiFi.persistent(false);
          WiFi.mode(WIFI_STA);
          WiFi.setAutoReconnect(false);
          WiFi.disconnect(false, false);
          WiFi.begin(candidate.ssid, candidate.wifiPassword);
          wifiStartedAt = millis();
          lastPrompt = millis();
          step = WifiCheck;
          Serial.println("Checking Wi-Fi now (up to 20 s)...");
        }
        break;
      case Host: {
        String h(line);
        h.trim();
        if (h.startsWith("mqtts://")) h.remove(0, 8);
        else if (h.startsWith("ssl://")) h.remove(0, 6);
        if (h.endsWith("/")) h.remove(h.length() - 1);
        if (h.endsWith(":8883")) h.remove(h.length() - 5);
        if (!h.length() || h.length() >= sizeof(candidate.host) ||
            h.length() != strspn(h.c_str(), "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")) {
          Serial.println("Use the broker DNS hostname and TLS port 8883.");
          break;
        }
        h.toCharArray(candidate.host, sizeof(candidate.host));
        step = User;
        break;
      }
      case User:
        if (store(candidate.user)) step = MqttPass;
        break;
      case MqttPass: {
        if (!store(candidate.mqttPassword) || !validCredentials(candidate)) break;
        Preferences prefs;
        const bool saved = prefs.begin(NVS_NAMESPACE, false) &&
                           prefs.putBytes(NVS_KEY, &candidate, sizeof(candidate)) == sizeof(candidate);
        prefs.end();
        if (!saved) { Serial.println("NVS write failed. Retry the last field."); break; }
        memset(&candidate, 0, sizeof(candidate));
        step = Closed;
        Serial.println("T28 settings saved.");
        return true;
      }
      case WifiCheck:
      case Closed: break;
    }
    return false;
  }
};
