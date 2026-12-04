#!/usr/bin/env bash
# One-shot Google Cloud deployment of the T28 Node-RED server. Run on the Mac:
#   cd node-red/cloud && ./gcp-deploy.sh      (PROJECT=<id> to override the gcloud default project)
# Creates (or reuses) an Always Free e2-micro VM, opens ports 80/443, uploads this folder,
# writes .env (asks for the dashboard password), and starts Node-RED + Caddy with Docker.
set -euo pipefail
cd "$(dirname "$0")"

NAME="${NAME:-t28-nodered}"
REGION="${REGION:-us-west1}"          # Always Free: us-west1, us-central1, us-east1
ZONE="${ZONE:-${REGION}-b}"
TAG="t28-web"

command -v gcloud >/dev/null || { echo "Install gcloud first: brew install --cask google-cloud-sdk"; exit 1; }
PROJECT="${PROJECT:-$(gcloud config get-value project 2>/dev/null || true)}"
[ -n "$PROJECT" ] || { echo "Run: gcloud init   (log in and pick your project), then run this again."; exit 1; }
echo "Project: $PROJECT  Zone: $ZONE  VM: $NAME"

gcloud services enable compute.googleapis.com --project "$PROJECT"

# Static external IP so the https://<ip>.sslip.io address never changes.
if ! gcloud compute addresses describe "$NAME-ip" --region "$REGION" --project "$PROJECT" >/dev/null 2>&1; then
  gcloud compute addresses create "$NAME-ip" --region "$REGION" --project "$PROJECT"
fi
IP=$(gcloud compute addresses describe "$NAME-ip" --region "$REGION" --project "$PROJECT" --format='value(address)')

if ! gcloud compute firewall-rules describe "$NAME-web" --project "$PROJECT" >/dev/null 2>&1; then
  gcloud compute firewall-rules create "$NAME-web" --project "$PROJECT" \
    --allow tcp:80,tcp:443 --target-tags "$TAG" --description "T28 Node-RED HTTPS"
fi

if ! gcloud compute instances describe "$NAME" --zone "$ZONE" --project "$PROJECT" >/dev/null 2>&1; then
  gcloud compute instances create "$NAME" --project "$PROJECT" --zone "$ZONE" \
    --machine-type e2-micro --address "$IP" --tags "$TAG" \
    --image-family ubuntu-2404-lts-amd64 --image-project ubuntu-os-cloud \
    --boot-disk-size 30GB --boot-disk-type pd-standard
  echo "Waiting for the VM to boot..."; sleep 40
fi

SITE_HOST="${IP//./-}.sslip.io"

# Reuse the server's .env if it already has one (e.g. a teammate redeploying), so the login and the
# key that decrypts the stored broker credentials stay the same.
if [ ! -f .env ]; then
  if gcloud compute ssh "$NAME" --zone "$ZONE" --project "$PROJECT" --command "test -f ~/t28-cloud/.env" 2>/dev/null; then
    echo "Using the existing .env from the VM."
    gcloud compute scp --zone "$ZONE" --project "$PROJECT" "$NAME":~/t28-cloud/.env .env
    chmod 600 .env
  fi
fi

# Otherwise .env is written locally once and never printed. Bcrypt hash uses the local Node-RED install.
if [ ! -f .env ]; then
  read -r -s -p "Choose the Node-RED login password (user: admin): " PW; echo
  BCRYPT=$(find "$(npm root -g 2>/dev/null || echo /usr/local/lib/node_modules)/node-red" \
           /usr/local/lib/node_modules/node-red /opt/homebrew/lib/node_modules/node-red \
           -maxdepth 4 -type d -name bcryptjs 2>/dev/null | head -1 || true)
  [ -n "$BCRYPT" ] || { echo "Node-RED not found. Install it first: npm install -g node-red"; exit 1; }
  echo "Password received; writing .env"
  HASH=$(PW="$PW" node -e "console.log(require('$BCRYPT').hashSync(process.env.PW, 10))")
  umask 077
  {
    echo "SITE_HOST=$SITE_HOST"
    echo "NR_USER=admin"
    echo "NR_PASS_HASH=${HASH//\$/\$\$}"
    echo "NR_CREDENTIAL_SECRET=$(openssl rand -hex 24)"
  } > .env
fi

cp ../T28-Workshop-Dashboard.json flows.json
gcloud compute ssh "$NAME" --zone "$ZONE" --project "$PROJECT" --command "mkdir -p ~/t28-cloud"
gcloud compute scp --zone "$ZONE" --project "$PROJECT" \
  Dockerfile settings.js flows.json docker-compose.yml Caddyfile .env deploy.sh "$NAME":~/t28-cloud/
gcloud compute ssh "$NAME" --zone "$ZONE" --project "$PROJECT" --command "cd ~/t28-cloud && chmod +x deploy.sh && ./deploy.sh"

cat <<EOF

Done. Give Caddy ~1 minute to get the HTTPS certificate, then open:
  Editor:    https://$SITE_HOST/
  Dashboard: https://$SITE_HOST/t28/workshop
  CSV:       https://$SITE_HOST/csv
Log in as admin with the password you chose. Then set the EMQX hostname and reader account
in the editor (README section 3) and press Deploy.
EOF
