# Smart Workshop Air Quality and Ventilation Monitor (CS 147, Team 28)
- Danial Bakhytov
- Julie Yao

An ESP32 measures CO₂, temperature, humidity and air pressure in a workshop. When CO₂ or temperature stays too high, the board turns on a red LED and beeps to ask for ventilation. Readings go over MQTT with TLS to an EMQX broker. A Node-RED server on Google Cloud shows a live dashboard, raises dashboard notifications, and writes every reading to a CSV log, so the system keeps running when no laptop is connected.

```
STCC4 + SHT41 ─┐
BMP280 ────────┼─ I²C ─ ESP32 ── Wi-Fi, MQTT over TLS :8883 ──▶ EMQX ──TLS──▶ Node-RED (Google Cloud e2-micro)
ATECC608A ─────┘          │                                                     ├─ Dashboard  /t28/workshop · /t28/history
                 OLED · LEDs · buzzer (local alarm, works without network)      ├─ CSV logs   /csv
                                                                                 └─ Editor     /
```

## Repository layout

| Path | What it is |
|---|---|
| `src/main.cpp` | Device firmware: sensors, alarm logic, OLED/LEDs, Wi-Fi, MQTT over TLS |
| `src/provision.cpp` | Stand-alone serial setup image (optional; `main.cpp` already includes setup) |
| `include/project_config.h` | Pins, topics, timings and alarm thresholds (most settings live here) |
| `include/boot_provision.h`, `include/credentials.h` | USB serial setup; stores Wi-Fi and MQTT credentials in NVS |
| `include/broker_ca.h` | Public root certificate used to verify the broker (DigiCert Global Root G2) |
| `node-red/T28-Workshop-Dashboard.json` | Node-RED flow: live dashboard, History page, gauges, notifications, CSV logging, CSV download page |
| `node-red/cloud/` | Docker deployment (Node-RED + Caddy HTTPS) and the one-command Google Cloud script |
| `node-red/local-dashboard.md` | Running the same flow on a laptop (development, demo fallback) |
| `docs/cloud-deployment-gcp.md` | Google Cloud deployment, EMQX accounts, phone access, troubleshooting |
| `docs/team-access.md` | How teammates get access to the server, dashboard, broker and data |
| `docs/testing-and-demo.md` | Unattended test plan and Demo Day script |

## Hardware

| Part | Interface | Address / pins |
|---|---|---|
| Adafruit STCC4 + SHT41 (CO₂, temperature, humidity) | I²C via STEMMA QT | 0x64. The SHT41 sits on the STCC4's secondary bus, so 0x44 does not appear in a scan. |
| BMP280 (pressure, backup temperature) | I²C | 0x76 |
| ATECC608A secure element | I²C | 0x60 |
| MPU6050 (on the lab board, not used) | I²C | 0x68 |
| SSD1306 OLED | SPI | CLK 18, MOSI 23, CS 5, DC 16, RST 17 |
| Red / yellow / green LEDs | GPIO | 2 / 4 / 15 |
| Buzzer | GPIO | 27 |
| Maintenance button (hold at reset to enter setup) | GPIO | 32 |

I²C runs on SDA 21 / SCL 22 at 100 kHz. Power the board from a 5 V wall adapter and add a 470–1000 µF capacitor between 3V3 and GND: Wi-Fi transmit bursts make the supply dip, which interrupts the CO₂ sensor.

## Timing: how often everything updates

| What | Interval | Where to change it |
|---|---|---|
| STCC4 CO₂ / SHT41 temperature and humidity measurement | Every 2.5 s (single-shot; result read 600 ms after the trigger) | `AIR_PERIOD_MS`, `AIR_CONVERSION_MS` in `src/main.cpp` |
| STCC4 warm-up after (re)start, readings marked invalid | 10 s | `STCC4_WARMUP_MS` in `src/main.cpp` |
| Sample: BMP280 read, alarm check, serial log line | Every 5 s (uses the latest STCC4 result if it is at most 6 s old) | `SAMPLE_MS` in `include/project_config.h` |
| Early warning (yellow LED blinking + one chirp) | After 3 consecutive samples ≥ 800 ppm CO₂ or ≥ 27 °C, so at least 15 s | `CO2_NOTICE_PPM`, `TEMP_NOTICE_C` in `include/project_config.h` |
| Board alarm (red LED + 3 beeps) | After 3 consecutive samples ≥ 1000 ppm CO₂ or ≥ 30 °C; the 3 beeps repeat every 15 s while the alarm lasts | `SAMPLES_TO_WARN`, `CO2_WARN_PPM`, `TEMP_WARN_C`, `ALARM_REPEAT_MS` (0 = beep once), `BUZZER_HZ` in `include/project_config.h` |
| OLED refresh / LED refresh | Every 1 s / every 100 ms (warning blink 1 Hz) | `loop()` and `updateLeds()` in `src/main.cpp` |
| MQTT publish → dashboard update → one CSV row | Every 30 s | `PUBLISH_MS` in `include/project_config.h` |
| New CSV file | Daily at local midnight (America/Los_Angeles) | `TZ` in `node-red/cloud/docker-compose.yml` |
| Dashboard "no data" warning (light turns yellow) | After 75 s without telemetry | Trigger node "75 s since last reading" and the Board light template in the flow |
| Trend charts | Last 1 hour (history resets when Node-RED restarts) | The four chart nodes in the flow |
| History page | Loaded from the CSV files when you pick a range or press Refresh (not live) | Function node "Load history from CSV" (`RANGES`, `GAP_MS`, `MAX_POINTS`) |
| MQTT reconnect | 1 s, doubling to a maximum of 30 s | `maintainNetwork()` in `src/main.cpp` |
| Serial setup window after reset | 8 s | `provisioning.open(8000)` in `src/main.cpp` |

## Settings reference

| Setting | File |
|---|---|
| Pins, device ID, MQTT topics, broker port, sample/publish intervals, alarm thresholds | `include/project_config.h` |
| STCC4 timing, status-flag rules, I²C speed | `src/main.cpp` (`AIR_*`, `STCC4_*` constants, `Wire.begin` in `setup()`) |
| Wi-Fi SSID/password, broker hostname, MQTT username/password | Not in code. Entered over USB serial and stored in the board's NVS (see Firmware below). |
| Broker root certificate | `include/broker_ca.h` |
| Dashboard gauge bands and notification text | Function node "Board light, gauge values, notifications" (`BANDS`) **and** the matching segments of the three gauge nodes |
| CSV folder and time zone (used for file dates and the `received_local` column) | `T28_LOG_DIR`, `TZ` in `node-red/cloud/docker-compose.yml` |
| Server hostname, Node-RED login, credential encryption key | `node-red/cloud/.env` (created by the deploy script, never committed; template in `.env.example`) |
| Login and access rules for the editor, dashboard and CSV page | `node-red/cloud/settings.js` |
| Cloud VM name, region, zone | `NAME`, `REGION`, `ZONE` variables at the top of `node-red/cloud/gcp-deploy.sh` |

## Firmware

Requirements: [PlatformIO](https://platformio.org/) (VS Code extension or CLI) and a USB cable.

```bash
pio run -e esp32dev -t upload          # add --upload-port /dev/cu.usbserial-XXXX if needed
pio device monitor -e esp32dev
```

**First-time setup (Wi-Fi and broker):** open the serial monitor, press EN on the board, then press Enter within 8 s (or hold the GPIO32 button during reset). Enter the Wi-Fi SSID and password, the EMQX hostname, and the device's MQTT username and password. Password fields are not echoed. The old settings are replaced only after every field is complete. The board then restarts and should print `MQTT connected over TLS`.

**Telemetry** goes to `iot/T28/project/telemetry` as JSON (`schema_version: 1`) with CO₂, temperature (SHT41, or BMP280 as a fallback), humidity, pressure, sensor status, RSSI and ventilation state. Online/offline status goes to `iot/T28/project/status` (retained; the MQTT last will is `offline`).

**Board LEDs and buzzer:**

| State | LED | Buzzer | Telemetry `ventilation.state` |
|---|---|---|---|
| Alarm: CO₂ ≥ 1000 ppm or ≥ 30 °C, 3 samples in a row | Red | 3 beeps, repeated every 15 s while it lasts | `ventilate` |
| Early warning: CO₂ ≥ 800 ppm or ≥ 27 °C, 3 samples in a row | Yellow, blinking | One chirp when it starts | `warning` |
| Fault: a sensor reading missing, or network/publish failed | Yellow, solid | — | `unknown` if CO₂ is missing |
| Normal: all readings valid, last publish succeeded | Green | — | `normal` |

**STCC4 notes:** the firmware sends the sensor commands itself because the Adafruit library reads the result without the 1 ms gap the sensor needs on the ESP32. It uses single-shot mode because continuous mode stopped returning data on this board while Wi-Fi was active. After 3 failed reads in a row it restarts the sensor.

## Cloud dashboard and data

- Deploy or redeploy: see [docs/cloud-deployment-gcp.md](docs/cloud-deployment-gcp.md). One command (`node-red/cloud/gcp-deploy.sh`) creates an Always Free e2-micro VM and starts Node-RED behind HTTPS.
- Dashboard `/t28/workshop`: a board light that follows the same rule as the LEDs, CO₂ / temperature / humidity gauges with red, yellow and green bands, a pop-up notification whenever a reading changes band, latest values, device status, and one-hour trend charts.
- History `/t28/history`: reads the CSV files back. Pick the last 3 h, 6 h, 12 h, 1 day or 3 days, or any logged day, to see CO₂, temperature, humidity and pressure as line charts (longer ranges are averaged into at most 720 points per line; missing data shows as a break in the line). Two tables list, for that range, every ventilation alert (warning or ventilate: start, end, duration, peak CO₂ and temperature, cause) and every disconnection (more than 75 s without telemetry: last reading, back online, missed readings, and whether the board restarted or lost the network). Each viewer's selection only changes their own screen.
- CSV `/csv`: one file per day, `t28-telemetry-YYYY-MM-DD.csv`, plus `t28-status-events.csv` for online/offline events. Each row has the UTC time, the local time with its offset (for example `2026-12-04T09:10:47-08:00`) and the zone (`PST`/`PDT`). Columns include `seq` (+1 every 30 s) and `uptime_s`, so gaps or reboots during unattended runs are easy to spot.
- The editor, dashboard and CSV page all require a login and are served only over HTTPS.
- Teammates: see [docs/team-access.md](docs/team-access.md). Live addresses and passwords are shared privately, never in this repository.

## Security measures

- MQTT over TLS on port 8883. The broker certificate is checked against the bundled DigiCert Global Root G2, and the board syncs time over NTP before connecting.
- No credentials in code. Wi-Fi and MQTT credentials are entered over USB and kept in NVS. Setup is only reachable in the 8 s window after reset or with the maintenance button.
- Least-privilege broker accounts: the device can only publish to `iot/T28/project/#`; Node-RED uses a separate read-only account.
- The cloud Node-RED requires a login and uses HTTPS. Server secrets live in `.env` on the server only.
- Known limits: flash encryption and Secure Boot are off (lab boards; eFuses are permanent). The firmware does not yet sign telemetry with the ATECC608A. The prebuilt mbedTLS in Arduino-ESP32 2.0.x does not check certificate validity dates.

## Documents

- [Cloud deployment (Google Cloud)](docs/cloud-deployment-gcp.md)
- [Team access](docs/team-access.md)
- [Testing and Demo Day plan](docs/testing-and-demo.md)
- [Running Node-RED locally](node-red/local-dashboard.md)
- [Generic Docker server deployment](node-red/cloud/README.md)
