#!/usr/bin/env bash
# Runs as root on the machine that becomes the image: provision.sh <container image>
set -euo pipefail

df -h /
systemctl start docker
docker pull "$1"
mkdir -p /opt/clotho
chmod +x /home/ubuntu/checkout/.github/scripts/*.sh /home/ubuntu/checkout/.github/runner-image/*.sh
docker run --rm -v /opt/clotho:/opt/clotho -v /home/ubuntu/checkout:/checkout -w /checkout "$1" \
    .github/runner-image/install-tools.sh
systemctl stop docker docker.socket
df -h /
du -sh /opt/clotho /var/lib/docker /var/lib/containerd || true
