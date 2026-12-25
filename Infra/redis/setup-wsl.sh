#!/usr/bin/env bash
# Installs Docker inside an Ubuntu WSL distribution. Safe to run again.
set -euo pipefail

sudo apt-get update
sudo apt-get install -y docker.io docker-compose-v2
sudo usermod -aG docker "$USER"

if [ -d /run/systemd/system ]; then
    sudo systemctl enable --now docker
else
    sudo service docker start
fi

echo "Done. Close this WSL terminal and open a new one so the docker group applies."
