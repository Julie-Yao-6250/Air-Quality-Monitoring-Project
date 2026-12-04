#pragma once

#include <Preferences.h>
#include <cstring>

constexpr char NVS_NAMESPACE[] = "t28-project";
constexpr char NVS_KEY[] = "connection-v1";

struct Credentials {
  char ssid[33], wifiPassword[65], host[254], user[129], mqttPassword[129];
};

template <size_t N>
inline bool hasValue(const char (&field)[N]) {
  return field[0] != '\0' && memchr(field, '\0', N) != nullptr;
}

inline bool validCredentials(const Credentials& c) {
  return hasValue(c.ssid) && memchr(c.wifiPassword, 0, sizeof(c.wifiPassword)) != nullptr && hasValue(c.host) &&
         hasValue(c.user) && hasValue(c.mqttPassword) &&
         strspn(c.host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") == strlen(c.host);
}

inline bool loadCredentials(Credentials& c) {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, true)) return false;
  const bool ok = prefs.getBytesLength(NVS_KEY) == sizeof(c) &&
                  prefs.getBytes(NVS_KEY, &c, sizeof(c)) == sizeof(c);
  prefs.end();
  return ok && validCredentials(c);
}
