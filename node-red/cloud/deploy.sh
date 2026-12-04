#!/usr/bin/env bash
# Run on a fresh Ubuntu 22.04/24.04 server from inside the uploaded folder.
set -euo pipefail
cd "$(dirname "$0")"
# 1 GB machines (GCP e2-micro) need swap for the Docker build.
if [ "$(free -m | awk '/Mem:/{print $2}')" -lt 2000 ] && ! swapon --show | grep -q .; then
  sudo fallocate -l 2G /swapfile && sudo chmod 600 /swapfile && sudo mkswap /swapfile && sudo swapon /swapfile
  echo '/swapfile none swap sw 0 0' | sudo tee -a /etc/fstab >/dev/null
fi
if ! command -v docker >/dev/null; then
  curl -fsSL https://get.docker.com | sudo sh
fi
[ -f ../T28-Workshop-Dashboard.json ] && cp ../T28-Workshop-Dashboard.json flows.json
[ -f .env ] || { cp .env.example .env; echo "Edit .env first (see README), then run this again."; exit 1; }
sudo docker compose up -d --build
sudo docker compose ps
