#!/usr/bin/env bash
# Installs Forgejo (SQLite, sign-in required, no registration) behind Caddy.
# Run on the server: sudo bash setup-forgejo.sh
set -euo pipefail

VERSION=15.0.14            # long-term support release
DOMAIN=git.stackframeapps.com
KEY=EB114F5E6C0DC2BCDD183550A4B61A2DC5923710   # Forgejo release signing key

[ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }
[ -e /etc/forgejo/app.ini ] && { echo "Forgejo is already configured (/etc/forgejo/app.ini exists). Nothing changed."; exit 1; }
getent hosts "$DOMAIN" >/dev/null || { echo "$DOMAIN does not resolve yet. Add the DNS record and wait a bit."; exit 1; }

case "$(dpkg --print-architecture)" in
  amd64) ARCH=amd64 ;;
  arm64) ARCH=arm64 ;;
  *) echo "Unsupported CPU."; exit 1 ;;
esac

echo "== Packages"
apt-get update -q
apt-get install -y -q git git-lfs gnupg wget

echo "== Download and verify Forgejo $VERSION"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
FILE=forgejo-$VERSION-linux-$ARCH
URL=https://code.forgejo.org/forgejo/forgejo/releases/download/v$VERSION/$FILE
wget -q -O "$TMP/$FILE" "$URL"
wget -q -O "$TMP/$FILE.asc" "$URL.asc"
export GNUPGHOME="$TMP/gnupg"; mkdir -m 700 "$GNUPGHOME"
gpg -q --keyserver keys.openpgp.org --recv-keys "$KEY"
gpg --status-fd 1 --verify "$TMP/$FILE.asc" "$TMP/$FILE" 2>/dev/null | grep -q "VALIDSIG .*$KEY" \
  || { echo "Signature check FAILED - not installing."; exit 1; }
install -m 755 "$TMP/$FILE" /usr/local/bin/forgejo

echo "== User and folders"
id git >/dev/null 2>&1 || adduser --system --shell /bin/bash --gecos 'Git Version Control' \
  --group --disabled-password --home /home/git git
install -d -o git -g git -m 750 /var/lib/forgejo
install -d -o root -g git -m 770 /etc/forgejo

echo "== Configuration"
secret() { /usr/local/bin/forgejo generate secret "$1"; }
cat > /etc/forgejo/app.ini <<EOF
APP_NAME = Stackframe Git
RUN_USER = git
WORK_PATH = /var/lib/forgejo

[server]
DOMAIN = $DOMAIN
ROOT_URL = https://$DOMAIN/
HTTP_ADDR = 127.0.0.1
HTTP_PORT = 3000
SSH_DOMAIN = $DOMAIN
LFS_START_SERVER = true
LFS_JWT_SECRET = $(secret LFS_JWT_SECRET)

[database]
DB_TYPE = sqlite3
PATH = /var/lib/forgejo/data/forgejo.db

[security]
INSTALL_LOCK = true
SECRET_KEY = $(secret SECRET_KEY)
INTERNAL_TOKEN = $(secret INTERNAL_TOKEN)

[oauth2]
JWT_SECRET = $(secret JWT_SECRET)

[service]
DISABLE_REGISTRATION = true
REQUIRE_SIGNIN_VIEW = true
EOF
chown root:git /etc/forgejo/app.ini
chmod 660 /etc/forgejo/app.ini

echo "== Service"
wget -q -O /etc/systemd/system/forgejo.service \
  https://codeberg.org/forgejo/forgejo/raw/branch/forgejo/contrib/systemd/forgejo.service
systemctl daemon-reload
systemctl enable --now forgejo
for _ in $(seq 30); do wget -q -O /dev/null http://127.0.0.1:3000/ && break; sleep 2; done

echo "== Caddy"
if ! grep -q "^$DOMAIN" /etc/caddy/Caddyfile; then
  cp /etc/caddy/Caddyfile /etc/caddy/Caddyfile.bak
  printf '\n%s {\n    reverse_proxy 127.0.0.1:3000\n}\n' "$DOMAIN" >> /etc/caddy/Caddyfile
  systemctl reload caddy
fi

echo "== Your account"
read -rp "Forgejo username: " NAME
read -rp "Email address: " MAIL
sudo -u git /usr/local/bin/forgejo --config /etc/forgejo/app.ini --work-path /var/lib/forgejo \
  admin user create --admin --username "$NAME" --email "$MAIL" --random-password --must-change-password
echo
echo "Done. Note the password above, then sign in at https://$DOMAIN/ and change it."
