# Node-RED Server Deployment (Docker + Caddy HTTPS)

This folder runs the T28 Node-RED flow on any Linux server: Node-RED with Dashboard 2 and CSV logging, behind Caddy with automatic HTTPS.

- **Google Cloud:** use `./gcp-deploy.sh`, which creates the VM and does everything below. See [docs/cloud-deployment-gcp.md](../../docs/cloud-deployment-gcp.md).
- **Any other Ubuntu 22.04/24.04 server:** follow the steps here.

| File | Purpose |
|---|---|
| `Dockerfile` | Node-RED image + Dashboard 1.36.1; seeds the T28 flow on first start only |
| `settings.js` | Login for the editor (`adminAuth`) and for the dashboard/CSV (`httpNodeAuth`); values come from `.env` |
| `docker-compose.yml` | Node-RED + Caddy; `TZ` and `T28_LOG_DIR` settings; named volumes for data and certificates |
| `Caddyfile` | HTTPS reverse proxy for `SITE_HOST` |
| `.env.example` | Template for `.env` (never commit `.env`) |
| `deploy.sh` | Runs on the server: adds swap on small machines, installs Docker, builds and starts |
| `gcp-deploy.sh` | Runs on your computer: Google Cloud end-to-end deployment |
| `tools/migrate-csv-local-time.js` | One-off: adds local-time columns to CSV files written before they existed |

## Manual deployment

1. Open inbound TCP 22, 80 and 443 on the server. Note its public IP, for example `34.12.56.78`; the site name is then `34-12-56-78.sslip.io`.
2. Copy this folder and the flow to the server (from the repository root):

   ```bash
   cp node-red/T28-Workshop-Dashboard.json node-red/cloud/flows.json
   scp -r node-red/cloud ubuntu@34.12.56.78:~/t28-cloud
   ```

3. On the server:

   ```bash
   cd ~/t28-cloud
   ./deploy.sh            # first run installs Docker, creates .env, then stops
   openssl rand -hex 24   # copy into NR_CREDENTIAL_SECRET
   sudo docker compose run --rm --entrypoint "" node-red npx node-red admin hash-pw
   nano .env              # SITE_HOST, NR_PASS_HASH (write every $ as $$), NR_CREDENTIAL_SECRET
   ./deploy.sh            # builds and starts; restarts automatically after reboots
   ```

4. Open `https://<SITE_HOST>/`, log in, and enter the EMQX hostname and read-only account as in [cloud-deployment-gcp.md §4](../../docs/cloud-deployment-gcp.md#4-connect-node-red-to-emqx-once).

## CSV logs

- Inside the container: `/data/logs/t28-telemetry-YYYY-MM-DD.csv` (one file per local day) and `t28-status-events.csv`.
- Columns: `received_utc, received_local, tz, device_id, seq, uptime_s, co2_ppm, temperature_c, humidity_pct, pressure_hpa, bmp280_temp_c, temperature_source, stcc4_valid, stcc4_status_flags, bmp280_read_ok, rssi_dbm, ventilation_state, ventilation_alert`.
- Time columns: `received_utc` is the server receive time in UTC (`2026-12-04T17:10:47.497Z`); `received_local` is the same moment in the `TZ` time zone with its offset (`2026-12-04T09:10:47-08:00`); `tz` is the zone abbreviation (`PST`, or `PDT` in summer). Spreadsheets can sort by either column. `t28-status-events.csv` has `received_utc, received_local, tz, status, retained`.
- Older files with only UTC (or without `tz`) can be converted with `tools/migrate-csv-local-time.js`. It keeps a `.bak` copy of each file it changes and skips files already converted. On the server:

  ```bash
  cd ~/t28-cloud
  sudo docker compose stop node-red
  sudo docker compose run --rm --no-deps -v $PWD/tools:/tools --entrypoint node node-red /tools/migrate-csv-local-time.js
  sudo docker compose start node-red
  ```

  Optional arguments: `[log_dir] [time_zone]`, defaults `/data/logs` and `$TZ` (America/Los_Angeles).
- Download in a browser at `https://<SITE_HOST>/csv`, or copy them out: `sudo docker compose cp node-red:/data/logs ./logs`.

## Common commands

```bash
sudo docker compose ps                  # status (node-red should be healthy)
sudo docker compose logs -f node-red    # live log
sudo docker compose restart node-red    # restart; also re-subscribes after EMQX permission changes
sudo docker compose up -d --build       # rebuild after changing Dockerfile/settings (existing flow is kept)
```
