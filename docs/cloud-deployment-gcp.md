# Cloud Deployment: Node-RED on Google Cloud (Always Free e2-micro)

This runs the dashboard and CSV logging on a small Google Cloud VM, so the system keeps working while every laptop is off. The board runs on wall power and talks to EMQX directly over Wi-Fi.

> Team members who only need to use or maintain the existing server: start with [team-access.md](team-access.md). This guide is for creating the server (or recreating it in a new project).

## 1. Architecture and cost

```
ESP32 ──TLS 8883──▶ EMQX ◀──TLS (read-only account)── GCP e2-micro VM (Ubuntu 24.04, us-west1)
                                                        └─ Docker
                                                           ├─ node-red: flow, Dashboard 2, CSV files in a volume
                                                           └─ caddy: automatic HTTPS at <IP-with-dashes>.sslip.io
```

- **Cost:** the Google Cloud free tier includes one e2-micro VM per month (us-west1, us-central1 or us-east1 only), 30 GB of standard persistent disk and 1 GB of North American egress per month; the external IP is not charged. The script creates exactly that: us-west1, e2-micro, 30 GB `pd-standard`. MQTT subscriptions are ingress (free), and dashboard/CSV traffic is far below 1 GB a month. The console's price estimate may still show a number; the billing report shows actual charges.
- **Requirement:** the project must be linked to a billing account (the free tier still needs one; you are not charged within the limits).
- **Unattended operation:** `restart: unless-stopped` brings Node-RED and Caddy back after a VM reboot. CSV files and the stored broker login live in Docker volumes.
- **Security:** only ports 80/443 (and Google's default SSH on 22) are open. The editor, dashboard and `/csv` require a login and are served only over HTTPS. `sslip.io` is a free DNS service that maps `1-2-3-4.sslip.io` to `1.2.3.4`, so no domain purchase is needed.

## 2. One-time setup on your computer (about 5 minutes)

1. In the [Google Cloud Console](https://console.cloud.google.com/), create a project (for example `t28-nodered-1234`; IDs must be globally unique) and link it to a billing account under **Billing**.
2. Install the gcloud CLI (macOS: `brew install --cask google-cloud-sdk`; other systems: [install guide](https://cloud.google.com/sdk/docs/install)) and Node-RED (`npm install -g node-red`; the deploy script uses it to hash the login password).
3. Run:

   ```bash
   gcloud init
   ```

   Log in in the browser, then pick (or create) the project. An error about the Compute Engine API at the end is normal for a new project; the deploy script enables it. You can skip the default region question.
4. If billing is not linked yet:

   ```bash
   gcloud billing accounts list
   gcloud billing projects link <PROJECT_ID> --billing-account <ACCOUNT_ID>
   ```

## 3. Deploy (about 10 minutes)

From the repository root:

```bash
cd node-red/cloud
./gcp-deploy.sh
```

The script:

1. Enables the Compute Engine API (the first time can take 1–2 minutes).
2. Reserves a **static external IP**, so the address never changes.
3. Creates the firewall rule `t28-nodered-web` for TCP 80/443.
4. Creates the VM `t28-nodered` (e2-micro, Ubuntu 24.04, 30 GB standard disk, us-west1-b).
5. Writes `node-red/cloud/.env`: if the VM already has one it is downloaded; otherwise the script **asks for a new Node-RED login password** (nothing is shown while you type) and generates the password hash and the credential encryption key. `.env` is never printed or committed.
6. Uploads the files, adds 2 GB of swap on the VM, installs Docker, and builds and starts the services.

The first `gcloud compute ssh` asks to create an SSH key: press Enter to accept the defaults (an empty passphrase is fine). At the end the script prints three addresses:

- Editor: `https://<SITE_HOST>/`
- Dashboard: `https://<SITE_HOST>/t28/workshop` (live) and `https://<SITE_HOST>/t28/history` (past data from the CSV files)
- CSV: `https://<SITE_HOST>/csv`

Caddy needs about a minute to obtain the HTTPS certificate. Log in as `admin` with the password you chose.

Options: `REGION=us-central1 ./gcp-deploy.sh` (free regions only), `PROJECT=<id> ./gcp-deploy.sh` to target a project other than the gcloud default.

## 4. Connect Node-RED to EMQX (once)

### 4.1 Create a read-only broker account for Node-RED

This account is created in the **EMQX console**, not in Node-RED. Node-RED only uses it to log in to the broker.

1. Log in to the [EMQX Platform console](https://cloud-intl.emqx.com/console/) and open the deployment the board uses (same hostname as in the board's serial setup).
2. **Access Control → Authentication → + Add**: username `t28-nodered-reader` and a new strong password (different from the board's account).
3. **Access Control → Authorization → Username tab → + Add**, with these two rules in this order:

   | Username | Topic | Action | Permission |
   |---|---|---|---|
   | `t28-nodered-reader` | `iot/T28/project/#` | Subscribe | Allow |
   | `t28-nodered-reader` | `#` | Publish and Subscribe | Deny |

   EMQX allows anything no rule matches, so the second rule is what blocks every other topic and all publishing.
4. Recommended: give the board's account the matching rules (`iot/T28/project/#` Publish Allow, then `#` Publish and Subscribe Deny). This page is good evidence of least privilege during the demo.

If the EMQX deployment is run by the course and you cannot open its console, ask a TA for a read-only account, or temporarily use the board's account in Node-RED and say in the demo that it is not least privilege.

### 4.2 Enter the broker in the editor

1. Open `https://<SITE_HOST>/` and log in.
2. Double-click **T28 telemetry** → pencil icon next to **Server**.
3. **Connection** tab: Server = EMQX hostname, Port = `8883`, tick **Use TLS** (keep certificate verification on), leave Client ID empty.
4. **Security** tab: the read-only username and password.
5. **Update → Done → Deploy** (top right).

Both MQTT nodes should show a green `connected`, and data should appear on the dashboard within 30 seconds. The login is stored on the server, encrypted with `NR_CREDENTIAL_SECRET` from `.env`.

**Important:** after changing any EMQX permission, restart Node-RED (section 6). Node-RED subscribes only when it connects; a subscription that EMQX refused earlier is not retried.

## 5. Verify

| Check | How | Expected |
|---|---|---|
| HTTPS | Browser address bar | Padlock, certificate from Let's Encrypt |
| Login required | Open `/csv` in a private window | Login prompt |
| Data arriving | Dashboard "Last received · sequence" | Updates every 30 s |
| CSV logging | `/csv` page | Today's file keeps growing |
| Auto-recovery | Console → VM → **Reset**, wait 2 minutes | Dashboard comes back, CSV keeps appending |
| Laptop offline | Close the laptop, open the dashboard on a phone with mobile data | `seq` keeps increasing |

### 5.1 Checking the dashboard from a phone while the laptop is off

The dashboard runs on Google Cloud and the board is on wall power, so closing or shutting down the laptop does not affect anything. Using mobile data proves the data is not coming through your local network or laptop.

1. Before closing the laptop, open the dashboard and note the sequence number (for example `#120 @ 01:10`).
2. Unplug the board's USB cable (wall power keeps it running) and check that the OLED still updates. Close or shut down the laptop.
3. Turn off Wi-Fi on the phone (iPhone: Settings → Wi-Fi → off, check 5G/LTE shows; Android: quick settings → Wi-Fi off, mobile data on).
4. Open `https://<SITE_HOST>/t28/workshop` in Safari or Chrome and log in.
5. Check that the board light and gauges show values, "Last received" is under 30 s old and its sequence is higher than in step 1 (+1 every 30 s, about +20 after 10 minutes), and "Last device status" says Online.
6. Optional: add the page to the home screen (Safari: Share → Add to Home Screen; Chrome: ⋮ → Add to Home screen).
7. `https://<SITE_HOST>/csv` shows the log files; growing file sizes mean logging continues.

## 6. Day-to-day operations

```bash
# On your computer
gcloud compute ssh t28-nodered --zone us-west1-b          # log in to the VM

# On the VM
cd ~/t28-cloud
sudo docker compose ps                                    # both containers should be Up (node-red: healthy)
sudo docker compose logs -f node-red                      # live log
sudo docker compose restart node-red                      # restart (also re-subscribes to MQTT)
sudo docker compose cp node-red:/data/logs ./logs         # copy CSV files out of the volume
```

Download all CSV files to your computer (or click them on the `/csv` page):

```bash
gcloud compute ssh t28-nodered --zone us-west1-b --command "cd ~/t28-cloud && sudo docker compose cp node-red:/data/logs ./logs"
gcloud compute scp --recurse t28-nodered:~/t28-cloud/logs ./t28-logs --zone us-west1-b
```

Each row records the time twice: `received_utc` (UTC) and `received_local` in the server's `TZ` (America/Los_Angeles) with its offset, followed by a `tz` column (`PST`/`PDT`). Files written before this change can be converted on the server with `tools/migrate-csv-local-time.js`, which keeps `.bak` copies; see [node-red/cloud/README.md](../node-red/cloud/README.md#csv-logs).

**Updating the flow:** edit in the browser editor and press Deploy; changes are saved on the server. To load the repository version instead, use **Import → select file → Replace** in the editor. Re-running `gcp-deploy.sh` rebuilds the image but keeps the existing flow and broker login.

## 7. Stopping and cost control

- Pause: Console → VM → **Stop**. A static IP that is not attached to a running VM is billed hourly, so release it if the VM stays off.
- Delete everything after the course:

  ```bash
  gcloud compute instances delete t28-nodered --zone us-west1-b
  gcloud compute addresses delete t28-nodered-ip --region us-west1
  gcloud compute firewall-rules delete t28-nodered-web
  ```

- Set a US$1 budget alert under **Billing → Budgets & alerts**.

## 8. Reading the dashboard

The **Air quality at a glance** section has a board light, three gauges and pop-up notifications.

**Board light** uses the same rule as the LEDs (`updateIndicators()` in `src/main.cpp`):

| Light | Condition |
|---|---|
| Red | Ventilation alarm: CO₂ ≥ 1000 ppm or temperature ≥ 30 °C for 3 samples in a row (board: red LED, 3 beeps every 15 s) |
| Yellow | Early warning: CO₂ ≥ 800 ppm or temperature ≥ 27 °C for 3 samples in a row (board: blinking yellow LED, one chirp); or a sensor reading is missing (board: solid yellow); or no telemetry for more than 75 s |
| Green | STCC4 and BMP280 readings valid, no warning, message published |

**Gauge bands** (single reading). The board's early warning uses the upper yellow bands for CO₂ (800) and temperature (27); the low bands and the humidity bands exist only on the dashboard:

| Reading | Red | Yellow | Green | Yellow | Red |
|---|---|---|---|---|---|
| CO₂ (300–2000 ppm) | — | < 350 (below outdoor level, check sensor) | 350–800 | 800–1000 (getting stuffy) | ≥ 1000 (ventilate; same as board alarm) |
| Temperature (0–40 °C) | < 10 | 10–16 | 16–27 | 27–30 | ≥ 30 (same as board alarm) |
| Relative humidity (0–100 %) | < 20 | 20–30 | 30–60 | 60–70 | ≥ 70 |

Reasoning: outdoor air is about 400 ppm CO₂, so readings well below 350 usually mean a sensor problem; 1000 ppm is a common indoor ventilation guideline; 30–60 % RH is a common comfort range; the temperature bands follow workshop comfort.

**Notifications:** when any reading moves into a different band, a pop-up appears at the top right of every open dashboard, colored by the worst current level (⚠️ yellow, 🚨 red, ✅ back to green).

A gauge shows a single reading while the red light needs 3 high samples in a row, so the needle can be in the red for a few seconds while the light is still green.

To change the bands, edit `BANDS` in the function node "Board light, gauge values, notifications" and the segments of the matching gauge node, then Deploy.

## 9. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `gcp-deploy.sh` reports a billing error | The project has no billing account; see section 2 |
| Certificate error or page does not load | Caddy needs 1–2 minutes for the certificate; check that the firewall rule exists and port 80 is reachable |
| MQTT nodes show disconnected | Wrong hostname or read-only account; check the account and rules in the EMQX console |
| MQTT nodes connected, but no dashboard or CSV data | (1) Board serial log shows `MQTT connected over TLS` and `[TX #n] ... local_write=ok`; (2) the board and Node-RED use exactly the same broker hostname; (3) EMQX console → Clients shows `T28-main` online; (4) the Subscribe Allow rule is listed before the Deny rule; (5) **restart Node-RED after any EMQX permission change** |
| VM is slow during the first build | e2-micro has 1 GB RAM; the first build takes several minutes; the script adds 2 GB swap |
| `docker compose ps` shows node-red unhealthy | Rebuild with the current `Dockerfile` (it copies `settings.js` to `/data`, where the health check reads it) |

## References

- [Google Cloud free tier: Compute Engine](https://cloud.google.com/free/docs/compute-getting-started)
- [Google Cloud free features](https://docs.cloud.google.com/free)
- [EMQX Cloud default authorization](https://docs.emqx.com/en/cloud/latest/deployments/default_authz.html)
