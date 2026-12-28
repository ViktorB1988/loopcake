#!/usr/bin/env bash
# Creates the QA and LIVE sites: loopcake-qa.stackframeapps.com and loopcake.stackframeapps.com,
# both behind the same password. It rewrites the whole Caddyfile: other sites on the server would be lost.
# Needs the DNS records for both. Run on the server: sudo bash setup-stages.sh
set -euo pipefail

LIVE=loopcake.stackframeapps.com
QA=loopcake-qa.stackframeapps.com
BASE=/var/www/loopcake
OLD=/var/www/site/loopcake
CADDY=/etc/caddy/Caddyfile
RUNNER=/home/runner/runner-config.yml

[ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }
for d in "$LIVE" "$QA"; do
  getent hosts "$d" >/dev/null || { echo "$d does not resolve yet. Add the DNS record and wait a bit."; exit 1; }
done

read -rp "Username for both sites: " QAUSER
read -rsp "Password for both sites: " PASS; echo
read -rsp "Repeat the password: " PASS2; echo
[[ $QAUSER =~ ^[A-Za-z0-9_-]+$ ]] || { echo "Use only letters, digits, - and _ in the username."; exit 1; }
[ -n "$PASS" ] && [ "$PASS" = "$PASS2" ] || { echo "Passwords are empty or differ."; exit 1; }
HASH=$(printf '%s\n' "$PASS" | caddy hash-password)
unset PASS PASS2

echo "== Folders (starting with the currently published version)"
mkdir -p "$BASE/stages" "$BASE/legal"
for s in live qa; do
  if [ ! -d "$BASE/stages/$s" ]; then
    mkdir -p "$BASE/stages/$s"
    cp -r "$OLD/app" "$OLD/host" "$OLD/model.mjs" "$OLD/snapshot.mjs" "$BASE/stages/$s/"
  fi
done
[ -d "$OLD/legal" ] && cp -r "$OLD/legal/." "$BASE/legal/"
chown -R viktor:viktor "$BASE/legal"
chmod -R a+rX "$BASE"

echo "== Web server"
site() { # domain, stage folder, extra line
  cat <<EOF

$1 {
    header Cache-Control no-cache
$3
    redir / /app/
    handle_path /legal/* {
        root * $BASE/legal
        file_server
    }
    handle {
        root * $BASE/stages/$2
        file_server
    }
}
EOF
}
write_caddy() { # name of the password directive
  cat <<EOF
stackframeapps.com {
    redir /loopcake* https://$LIVE/app/
    respond 404
}

www.stackframeapps.com {
    redir https://stackframeapps.com{uri}
}

git.stackframeapps.com {
    reverse_proxy 127.0.0.1:3000
}
EOF
  site "$LIVE" live "    @pages not path /api/* /legal/*
    $1 @pages {
        $QAUSER $HASH
    }"
  site "$QA" qa "    $1 {
        $QAUSER $HASH
    }"
}
NEW=$(mktemp)
write_caddy basic_auth > "$NEW"
# older Caddy versions call it basicauth
caddy validate --config "$NEW" --adapter caddyfile >/dev/null 2>&1 || write_caddy basicauth > "$NEW"
caddy validate --config "$NEW" --adapter caddyfile >/dev/null || { echo "Caddy rejects the new configuration; nothing changed."; exit 1; }
cp "$CADDY" "$CADDY.bak"
install -m 644 "$NEW" "$CADDY"
rm -f "$NEW"
systemctl reload caddy

echo "== Runner: allow jobs to write the stage folders"
if ! grep -q "^container:" "$RUNNER"; then
  printf 'container:\n  valid_volumes:\n    - %s/stages\n' "$BASE" >> "$RUNNER"
  systemctl restart forgejo-runner
fi

echo "Done. https://$LIVE and https://$QA are set up."
