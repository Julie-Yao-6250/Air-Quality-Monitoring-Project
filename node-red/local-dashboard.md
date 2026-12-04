# Running the Dashboard Locally

Use this for development or as a demo fallback. The production copy runs on Google Cloud ([docs/cloud-deployment-gcp.md](../docs/cloud-deployment-gcp.md)); a local copy stops when the laptop sleeps.

## First run

Requirements: Node.js 22 and Node-RED (`npm install -g node-red`). Use a separate Node-RED user folder and port so other lab flows are untouched:

```bash
T28_NR="$HOME/.node-red-t28"
mkdir -p "$T28_NR"
npm install --prefix "$T28_NR" --no-audit --no-fund @flowfuse/node-red-dashboard@1.36.1
T28_LOG_DIR="$T28_NR/logs" node-red --userDir "$T28_NR" --port 1881 -D uiHost=127.0.0.1
```

`uiHost=127.0.0.1` keeps the editor and dashboard reachable only from this computer. `T28_LOG_DIR` is where the CSV files go (without it the flow writes to `/data/logs`, the server path).

1. Open the editor at <http://127.0.0.1:1881/> → menu (top right) → **Import** → select `node-red/T28-Workshop-Dashboard.json` → **Import**.
2. Double-click **T28 telemetry** → pencil next to **Server** → **Connection**: EMQX hostname, port 8883, TLS on (keep certificate verification). The JSON deliberately leaves the hostname empty.
3. **Security**: the read-only MQTT account (see [cloud-deployment-gcp.md §4.1](../docs/cloud-deployment-gcp.md#41-create-a-read-only-broker-account-for-node-red)). **Update → Done → Deploy**.
4. Open the dashboard at <http://127.0.0.1:1881/t28/workshop>. Green `connected` under both MQTT nodes means Node-RED reached the broker. Status usually arrives first; values appear within one or two 30 s publish cycles. CSV files: <http://127.0.0.1:1881/csv>.

Later runs only need the last command. Stop with Ctrl+C.

## Reading the dashboard

- **Air quality at a glance:** board light (same rule as the LEDs), CO₂ / temperature / humidity gauges with colored bands, and pop-up notifications when a reading changes band. See [cloud-deployment-gcp.md §8](../docs/cloud-deployment-gcp.md#8-reading-the-dashboard).
- **Latest measurements:** CO₂, temperature (with its source, SHT41 or BMP280), humidity, pressure, ventilation state. Missing readings show "Unavailable" and are skipped on the charts instead of being drawn as zero.
- **Device & connection:** last online/offline status, a "no reading for 75 s" warning, the time and sequence number of the last message, and sensor/Wi-Fi status.
- **Past hour:** trend charts for the current Node-RED run (a restart starts new chart history).
- Only messages with `schema_version: 1` and `device_id: T28-main` are shown.

## Matching the serial log

The board must run the `esp32dev` firmware (`src/main.cpp`). If serial shows "Upload the T28 runtime", the stand-alone setup image is on the board; upload `esp32dev`.

The serial log prints a `[SAMPLE]` line every 5 s and a `[TX #n]` line with the topic, size and JSON every 30 s. `local_write=ok` (OLED `TX:OK`) only means the publish call succeeded locally; the dashboard's "Last received" time and sequence number confirm it actually arrived.

```bash
pio run -e esp32dev -t upload --upload-port /dev/cu.usbserial-0001
pio device monitor -e esp32dev --port /dev/cu.usbserial-0001
```

If the dashboard stays empty while serial shows `local_write=ok`, check in order: the same broker hostname on both sides, the account permissions, and the topics. After changing EMQX permissions, restart Node-RED.
