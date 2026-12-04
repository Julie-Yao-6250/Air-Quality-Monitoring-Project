# Team Access

How teammates get access to the code, the cloud server, the dashboard, the broker and the logged data. **This repository is public: never commit passwords, `.env`, broker hostnames with accounts, or the live server address.** Share those privately (password manager, private chat or email).

## What to share privately

The repository owner sends each teammate:

| Item | Example form | Used for |
|---|---|---|
| Dashboard address `SITE_HOST` | `https://<ip-with-dashes>.sslip.io` | Dashboard, CSV page, editor |
| Node-RED login | user `admin` + password | Logging in to the dashboard, `/csv` and the editor |
| Google Cloud project ID | `t28-nodered-xxxx` | Managing the VM with gcloud |
| EMQX hostname (+ board account only if they will re-provision a board) | `xxxx.emqxsl.com` | Board serial setup, broker console |

## 1. Owner: grant access (once per teammate)

**GitHub:** repository **Settings → Collaborators → Add people** (needed only to push).

**Google Cloud** (lets them SSH into the VM, restart services and copy CSV files). In the [IAM page](https://console.cloud.google.com/iam-admin/iam) of the project: **Grant access** → the teammate's Google account → roles **Compute Instance Admin (v1)** and **Service Account User** → Save. Or from a terminal:

```bash
gcloud projects add-iam-policy-binding <PROJECT_ID> --member=user:<teammate-email> --role=roles/compute.instanceAdmin.v1
gcloud projects add-iam-policy-binding <PROJECT_ID> --member=user:<teammate-email> --role=roles/iam.serviceAccountUser
```

Billing stays with the owner; teammates cannot change it with these roles.

**EMQX** (optional; only if they need the broker console): EMQX Platform console → your organization → **Users / Members** → invite their email.

**Node-RED:** send the `admin` password privately. All teammates share this login.

## 2. Teammate: set up your computer

```bash
git clone https://github.com/Julie-Yao-6250/Air-Quality-Monitoring-Project.git
cd Air-Quality-Monitoring-Project
```

- **Firmware:** install [PlatformIO](https://platformio.org/install), then `pio run -e esp32dev` to build and `pio run -e esp32dev -t upload` to flash. Uploading new firmware does **not** erase the Wi-Fi/MQTT settings stored on the board, so a board that is already set up keeps working. To set up a board from scratch, follow "First-time setup" in the [README](../README.md#firmware).
- **Dashboard and data (browser only):** open the shared address, log in as `admin`. Dashboard: `/t28/workshop`. CSV files: `/csv` (click a file to download).
- **Server management (optional):** install the [gcloud CLI](https://cloud.google.com/sdk/docs/install), then:

  ```bash
  gcloud init                                   # log in with the account the owner added; pick the shared project
  gcloud compute ssh t28-nodered --zone us-west1-b
  cd ~/t28-cloud && sudo docker compose ps      # check status
  ```

  Common tasks (restart, logs, copying CSV files) are in [cloud-deployment-gcp.md, section 6](cloud-deployment-gcp.md#6-day-to-day-operations).

## 3. Redeploying from a teammate's computer

Running `node-red/cloud/gcp-deploy.sh` against the shared project is safe: it reuses the existing IP, firewall rule and VM, and downloads the server's `.env` instead of creating a new one, so the login and the stored broker credentials are kept. Use `PROJECT=<PROJECT_ID> ./gcp-deploy.sh` if your gcloud default project is different.

## 4. Changing the Node-RED password

```bash
node-red admin hash-pw                          # on your computer; copy the $2b$... hash
gcloud compute ssh t28-nodered --zone us-west1-b
cd ~/t28-cloud && nano .env                     # replace NR_PASS_HASH; write every $ as $$
sudo docker compose up -d                       # applies the new password
```

Then delete your local `node-red/cloud/.env` (or update it the same way) and share the new password privately.

## 5. Removing access

Remove the teammate's roles on the Google Cloud IAM page, remove them from GitHub collaborators and EMQX, and change the Node-RED password (section 4).
