# Testing Plan and Demo Day Script

Grading criteria for the Week 10 demo: **end-to-end system works live, security mitigations shown, design justification, and individual panel questions.** Kits are returned at the end of the team's demo, so back up CSV files and screenshots beforehand.

---

## A. Unattended test (laptop offline)

### A1. Pre-checks (about 15 minutes)

| # | Step | Pass when |
|---|---|---|
| 1 | Power the board from a 5 V wall adapter; add 470–1000 µF + 0.1 µF between 3V3 and GND | OLED shows readings after power-up |
| 2 | Serial monitor: `pio device monitor -e esp32dev` | I²C scan (0x60/0x64/0x68/0x76), `[STCC4] ready`, `Wi-Fi connected`, `MQTT connected over TLS` |
| 3 | Watch `[SAMPLE]` lines for 2 minutes | CO₂/T/RH mostly have values and `temp_source=sht41`. An occasional `--` is fine; constant `--` means a power problem |
| 4 | Watch `[TX #n]` lines | One `local_write=ok` every 30 s |
| 5 | Open the cloud dashboard `/t28/workshop` | "Last received" time and `#seq` match the serial log; device status Online |
| 6 | Open `/csv` | Today's `t28-telemetry-YYYY-MM-DD.csv` exists and grows |

### A2. Disconnect the laptop (core test)

1. Note the current `seq` and time (for example `#42 @ 23:40`).
2. Unplug USB (wall power keeps the board running). Close or shut down the laptop.
3. On a phone with mobile data (Wi-Fi off), open the dashboard: after 10 minutes `seq` should be about 20 higher. Details: [cloud-deployment-gcp.md §5.1](cloud-deployment-gcp.md#51-checking-the-dashboard-from-a-phone-while-the-laptop-is-off).
4. Leave it running overnight.

### A3. Next-morning check (about 10 minutes)

1. Open the dashboard **History** page, pick **12 h** (or the overnight date), and screenshot the charts and the two tables. The Disconnections table lists every gap of more than 75 s and says whether the board restarted.
2. Download the CSV files from `/csv`.
3. Check:
   - `seq` is continuous (+1 every 30 s). A gap means the device was offline or a publish failed.
   - `uptime_s` never drops back to 0 unexpectedly (that means the ESP32 restarted: power loss or brownout).
   - The share of rows with `stcc4_valid = true` (shows whether the power supply is stable).
   - The number of offline/online events in `t28-status-events.csv`.
4. Keep the History screenshots (or a spreadsheet plot) as evidence of continuous operation.

Quick summary (column 5 = `seq`, column 13 = `stcc4_valid`):

```bash
f=~/Downloads/t28-telemetry-2026-12-04.csv
awk -F, 'NR>1{n++; if($13=="true")v++; if(p && $5!=p+1)g++; p=$5} END{print n" rows, "v" valid CO2, "g+0" seq gaps"}' "$f"
```

### A4. Alarm test (about 5 minutes)

1. Breathe slowly toward the sensor for 10–20 s (or put it in a bag and breathe into the opening).
2. When CO₂ passes 800 ppm, the dashboard shows a yellow ⚠️ notification and the CO₂ gauge enters the yellow band. After 3 consecutive samples (about 15 s) the board's yellow LED starts blinking, the buzzer chirps once, and the OLED shows `Air: warning`.
3. After CO₂ passes 1000 ppm for **3 consecutive samples (about 15 s)**: red LED, 3 beeps (repeated every 15 s while it lasts), OLED shows `Air: ventilate`; a red 🚨 notification appears.
4. Within 30 s the dashboard board light turns red and Ventilation shows **Ventilate**.
5. When CO₂ drops, the red LED turns off, the status returns to Normal, and a green ✅ notification appears.
6. Time how long it takes from breathing to the dashboard change; you will use it in the demo.

### A5. Failure drills (optional, shows robustness)

| Scenario | Action | Expected |
|---|---|---|
| Wi-Fi lost | Turn off the router/hotspot for 30 s | Yellow LED; after 75 s the dashboard light turns yellow with "no telemetry", device status Offline (MQTT last will); reconnects by itself |
| Sensor unplugged | Unplug the STCC4 STEMMA cable | CO₂ shows Unavailable, temperature switches to BMP280; recovers when plugged back in |
| Power loss | Unplug and replug wall power | Reconnects to Wi-Fi and the broker; in the CSV `uptime_s` and `seq` restart from the beginning |

---

## B. Demo Day

### B1. 30 minutes before

- [ ] Board on wall power; cloud dashboard updating
- [ ] Phone hotspot as backup Wi-Fi (ideally already stored on the board via serial setup)
- [ ] Browser tabs: dashboard, `/csv`, Node-RED editor (flow view), EMQX console (authorization page), `src/main.cpp`, `include/broker_ca.h`
- [ ] Overnight CSV chart screenshot
- [ ] Fallback: Node-RED runs locally on the laptop ([local-dashboard.md](../node-red/local-dashboard.md))

### B2. Script (6–8 minutes, leaving time for questions)

| Time | Who | Content | Criterion |
|---|---|---|---|
| 0:00–0:45 | Member A | Problem: remind people to ventilate when workshop CO₂ or temperature is too high. Walk through the hardware: ESP32, STCC4 + SHT41, BMP280, OLED, LEDs, buzzer, ATECC608A | Context |
| 0:45–1:30 | Member A | Architecture: ESP32 → (Wi-Fi, MQTT over TLS 8883) → EMQX → (TLS, read-only account) → Node-RED on Google Cloud → dashboard + CSV. The local alarm works without the network | Design |
| 1:30–3:30 | Member B | **Live end-to-end:** OLED readings → same readings and rising `#seq` on the dashboard → breathe on the sensor → blinking yellow LED + chirp and a yellow notification, then red LED + repeated beeps and a red notification → dashboard shows Ventilate → open `/csv` and show the new rows → overnight chart proves it ran with the laptop off | End-to-end |
| 3:30–5:30 | Member C | **Security mitigations** (B3), each with live evidence | Security |
| 5:30–7:00 | Member D | **Design trade-offs** (B4) | Design |
| 7:00– | Everyone | Questions | Individual |

With 2–3 members, merge segments, but **everyone should be able to present any part.**

### B3. Security mitigations (Lab 6)

| Mitigation | How to show it live | Limits to state honestly |
|---|---|---|
| Transport security | Serial `MQTT connected over TLS`; code: `WiFiClientSecure`, port 8883, `tls.setCACert(BROKER_CA)`; `broker_ca.h` is DigiCert Global Root G2; no `setInsecure` | The prebuilt mbedTLS in Arduino-ESP32 2.0.x does not check certificate validity dates (we found the same issue in our peer review). We sync NTP before connecting, but date checking depends on how the library was built |
| Credential storage | No passwords in code; credentials entered over USB into NVS; password fields not echoed | Flash encryption is off (`flash_encryption=0` at boot), so someone with physical access could read NVS |
| Limited setup entry | Setup only in the 8 s window after reset or with the GPIO32 button; old settings kept until the new ones are complete | Anyone with USB access during that window can change settings |
| Least-privilege accounts | EMQX console: the board can only publish, Node-RED can only subscribe, both limited to `iot/T28/project/#` | Show the console page or a screenshot |
| Device presence | MQTT last will: after power loss the broker publishes a retained `offline` and the dashboard shows Offline | — |
| Cloud access control | Editor, dashboard and CSV require login (`adminAuth` / `httpNodeAuth`), HTTPS only | One shared account, no roles |
| Secure element | ATECC608A on the bus at 0x60; Activity 8 used it for message signing, tamper and replay detection | The project firmware does not sign telemetry yet (possible improvement) |
| Boot security | Boot log prints `ABS_DONE_0/1` and `flash_encryption`; state the status honestly | Secure Boot is off: burning eFuses on a borrowed lab board is permanent |

### B4. Design trade-offs

- **Radio: Wi-Fi.** The workshop already has Wi-Fi, so the board connects straight to a cloud broker over TLS with no gateway, and bandwidth is plentiful. The cost is power: transmit bursts draw high peak current. We measured the supply dipping when Wi-Fi started, which interrupted the CO₂ sensor, so we chose wall power and added a bulk capacitor. LoRa uses less power and reaches farther but needs a gateway and has little bandwidth; BLE needs a phone or gateway to relay.
- **Power: 5 V wall adapter.** The device must monitor continuously and alarm locally in real time, so it does not deep-sleep. The cost: it is not portable and stops on power loss (the last will makes the dashboard show Offline). Battery power would need deep sleep and longer publish intervals, giving up real-time alarms.
- **Sampling and publishing:** sample every 5 s, publish every 30 s. The alarm decision runs on the device (3 high samples in a row), so it works when the network is down and ignores single noisy readings. The publish interval balances dashboard freshness against traffic and broker load.
- **Sensors:** the STCC4 is small and low power and connects without soldering via STEMMA QT (earlier soldering caused a short). Its SHT41 provides temperature/humidity compensation. The BMP280 adds pressure and is the backup temperature source. The STCC4 runs in single-shot mode because continuous mode stopped returning data while Wi-Fi was active, a trade-off found during debugging.
- **Architecture:** managed EMQX handles TLS and access rules more reliably than a self-hosted broker. Node-RED on a Google Cloud Always Free e2-micro VM (Docker + Caddy HTTPS) keeps the dashboard and logging running with laptops off. We chose a VM over hosted Node-RED services because it is free, keeps CSV files persistently, and gives full control over login and HTTPS. Daily CSV files with `seq` and `uptime_s` make data completeness auditable.

### B5. Panel questions to prepare (everyone)

1. What happens to one reading from the sensor to the dashboard? Which protocol and protection at each hop?
2. Why sync NTP before starting TLS?
3. If someone steals the board, what can they get, and how would you mitigate it? (NVS in plain text → flash encryption; rotate the MQTT password; revoke the account on the broker)
4. Can someone impersonate the device and send fake data? (Needs the publish account; access rules limit topics; ATECC608A signing would go further)
5. Why 1000 ppm and 30 °C? Why 3 samples in a row? Why the 800 ppm warning band?
6. What happens when Wi-Fi drops? How does the dashboard know the device is offline? (Last will + 75 s timeout)
7. Why wall power instead of a battery? What would you change for battery power?
8. Why single-shot mode for the STCC4? How did you find it was a power problem? (Enabling brownout detection caused a reset when Wi-Fi started)
9. How does the CSV prove the system ran continuously while unattended?
10. What is the ATECC608A for, and why doesn't the current firmware use it?

### B6. If something goes wrong live

| Problem | What to do |
|---|---|
| Venue Wi-Fi does not work | Press EN, press Enter within 8 s, run setup and switch to the phone hotspot |
| Cloud dashboard unreachable | Switch to local Node-RED on the laptop (same flow) |
| CO₂ shows `--` | Explain the power issue and the temperature fallback; show valid CO₂ in the overnight CSV |
| Alarm does not trigger after breathing | Wait for 3 samples (15 s); check that serial CO₂ is above 1000; explain the logic with the code |
