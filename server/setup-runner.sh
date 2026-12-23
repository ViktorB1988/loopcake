#!/usr/bin/env bash
# Installs the Forgejo Actions runner; test jobs run in Docker containers.
# First create a runner in Forgejo (Settings > Actions > Runners) to get the UUID and token.
# Run on the server: sudo bash setup-runner.sh
set -euo pipefail

VERSION=12.13.3
URL_FORGEJO=https://git.stackframeapps.com/
IMAGE=data.forgejo.org/oci/node:22-bookworm
KEY=EB114F5E6C0DC2BCDD183550A4B61A2DC5923710   # Forgejo release signing key
CONFIG=/home/runner/runner-config.yml

[ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }
[ -e "$CONFIG" ] && { echo "The runner is already configured ($CONFIG exists). Nothing changed."; exit 1; }

case "$(dpkg --print-architecture)" in
  amd64) ARCH=amd64 ;;
  arm64) ARCH=arm64 ;;
  *) echo "Unsupported CPU."; exit 1 ;;
esac

read -rp "Runner UUID: " UUID
read -rsp "Runner token (stays hidden): " TOKEN; echo
[[ $UUID =~ ^[0-9a-fA-F-]{36}$ ]] || { echo "That UUID does not look right."; exit 1; }
[[ $TOKEN =~ ^[0-9a-fA-F]{40}$ ]] || { echo "That token does not look right (40 characters)."; exit 1; }

echo "== Docker and tools"
apt-get update -q
apt-get install -y -q docker.io git gnupg wget
systemctl enable --now docker

echo "== Download and verify the runner $VERSION"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
FILE=forgejo-runner-$VERSION-linux-$ARCH
URL=https://code.forgejo.org/forgejo/runner/releases/download/v$VERSION/$FILE
wget -q -O "$TMP/$FILE" "$URL"
wget -q -O "$TMP/$FILE.asc" "$URL.asc"
export GNUPGHOME="$TMP/gnupg"; mkdir -m 700 "$GNUPGHOME"
gpg -q --keyserver keys.openpgp.org --recv-keys "$KEY"
gpg --status-fd 1 --verify "$TMP/$FILE.asc" "$TMP/$FILE" 2>/dev/null | grep -q "VALIDSIG .*$KEY" \
  || { echo "Signature check FAILED - not installing."; exit 1; }
install -m 755 "$TMP/$FILE" /usr/local/bin/forgejo-runner

echo "== User and configuration"
id runner >/dev/null 2>&1 || useradd --create-home runner
usermod -aG docker runner
install -m 600 -o runner -g runner /dev/null "$CONFIG"
cat > "$CONFIG" <<EOF
runner:
  capacity: 1
server:
  connections:
    forgejo:
      url: $URL_FORGEJO
      uuid: $UUID
      token: $TOKEN
      labels:
        - ubuntu-latest:docker://$IMAGE
EOF

echo "== Service"
cat > /etc/systemd/system/forgejo-runner.service <<EOF
[Unit]
Description=Forgejo Runner
After=docker.service
Requires=docker.service

[Service]
ExecStart=/usr/local/bin/forgejo-runner daemon -c $CONFIG
User=runner
WorkingDirectory=/home/runner
Restart=on-failure
RestartSec=10

[Install]
WantedBy=multi-user.target
EOF
systemctl daemon-reload
systemctl enable --now forgejo-runner
sleep 5
systemctl is-active forgejo-runner >/dev/null && echo "Done. The runner is running." \
  || { echo "The runner did not start:"; journalctl -u forgejo-runner -n 20 --no-pager; exit 1; }
