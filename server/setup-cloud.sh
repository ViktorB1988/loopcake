#!/usr/bin/env bash
# Installs (or updates) the cloud storage service for QA and LIVE, each with its own accounts and projects.
# Run after setup-stages.sh, on the server, with the .mjs files of this folder next to it:  sudo bash setup-cloud.sh
# Safe to run again: it updates the program and keeps all data.
set -euo pipefail

SRC=$(cd "$(dirname "$0")" && pwd)
APP=/opt/loopcake-cloud
DATA=/var/lib/loopcake-cloud
CONF=/etc/loopcake-cloud
CADDY=/etc/caddy/sites/loopcake.caddy
[ -f "$CADDY" ] || CADDY=/etc/caddy/Caddyfile   # a server where setup-stages.sh has not yet moved the sites out
declare -A DOMAIN=([live]=loopcake.stackframeapps.com [qa]=loopcake-qa.stackframeapps.com)
declare -A PORT=([live]=8790 [qa]=8791)

[ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }
for f in cloud.mjs store.mjs config.mjs cli.mjs; do
  [ -f "$SRC/$f" ] || { echo "$f is missing next to this script."; exit 1; }
done

echo "== Node.js"
command -v node >/dev/null || { apt-get update; apt-get install -y nodejs; }
node -e 'process.exit(+process.versions.node.split(".")[0] >= 18 ? 0 : 1)' || { echo "Node 18 or newer is needed, found $(node -v)."; exit 1; }
NODE=$(command -v node)

echo "== Program and folders"
id loopcake >/dev/null 2>&1 || useradd --system --home-dir "$DATA" --shell /usr/sbin/nologin loopcake
install -d -m 755 "$APP" "$CONF"
install -m 644 "$SRC"/{cloud,store,config,cli}.mjs "$APP/"
install -d -m 700 -o loopcake -g loopcake "$DATA" "$DATA/live" "$DATA/qa"
for s in live qa; do
  cat > "$CONF/$s.env" <<EOF
LOOPCAKE_DATA=$DATA/$s
LOOPCAKE_PORT=${PORT[$s]}
LOOPCAKE_BASE_URL=https://${DOMAIN[$s]}
LOOPCAKE_QUOTA_MB=100
EOF
done

echo "== Service"
cat > /etc/systemd/system/loopcake-cloud@.service <<EOF
[Unit]
Description=Loopcake cloud storage (%i)
After=network.target

[Service]
User=loopcake
EnvironmentFile=$CONF/%i.env
ExecStart=$NODE $APP/cloud.mjs
Restart=on-failure
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
ReadWritePaths=$DATA/%i

[Install]
WantedBy=multi-user.target
EOF
# Accounts:  sudo loopcake-cloud qa invite anna
cat > /usr/local/bin/loopcake-cloud <<EOF
#!/usr/bin/env bash
[ "\$1" = qa ] || [ "\$1" = live ] || { echo "Usage: sudo loopcake-cloud qa|live invite <name> | list | remove <name> --yes"; exit 1; }
cd /
set -a; . "$CONF/\$1.env"; set +a
shift
exec runuser -u loopcake -- $NODE $APP/cli.mjs "\$@"
EOF
chmod 755 /usr/local/bin/loopcake-cloud
systemctl daemon-reload
systemctl enable loopcake-cloud@live loopcake-cloud@qa
systemctl restart loopcake-cloud@live loopcake-cloud@qa

echo "== Web server: pass /api/ on to the service"
NEW=$(mktemp)
cp "$CADDY" "$NEW"
for s in live qa; do
  d=${DOMAIN[$s]}
  grep -q "^$d {" "$NEW" || { echo "$d is not in $CADDY: run setup-stages.sh first."; exit 1; }
  grep -q "reverse_proxy 127.0.0.1:${PORT[$s]}\$" "$NEW" && continue
  # Inside the site block: add the /api/ route, and leave /api/ out of the site password
  # (the service has its own sign-in, which uses the same header).
  awk -v head="$d {" -v port="${PORT[$s]}" '
    $0 == head { inside = 1; print; print "    handle /api/* {\n        reverse_proxy 127.0.0.1:" port "\n    }"; next }
    inside && /^}/ { inside = 0 }
    inside && /^    basic_?auth \{/ { print "    @pages not path /api/*"; sub(/\{/, "@pages {") }
    { print }
  ' "$NEW" > "$NEW.next"
  mv "$NEW.next" "$NEW"
done
caddy validate --config "$NEW" --adapter caddyfile >/dev/null || { echo "Caddy rejects the new configuration; nothing changed there."; exit 1; }
if ! cmp -s "$NEW" "$CADDY"; then
  cp "$CADDY" "$CADDY.bak"
  install -m 644 "$NEW" "$CADDY"
  systemctl reload caddy
fi
rm -f "$NEW"

echo "== Check"
sleep 2
for s in live qa; do
  curl -fsS "http://127.0.0.1:${PORT[$s]}/api/ping" >/dev/null || { echo "The $s service does not answer: journalctl -u loopcake-cloud@$s"; exit 1; }
done
echo "Done. Invite someone with:  sudo loopcake-cloud qa invite <name>"
