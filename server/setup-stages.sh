#!/usr/bin/env bash
# Creates the QA and LIVE sites: loopcake-qa.stackframeapps.com and loopcake.stackframeapps.com,
# both behind the same password. Their configuration is its own file, /etc/caddy/sites/loopcake.caddy, which the
# Caddyfile imports. Other sites stay as they are. (Loopcake blocks still in the Caddyfile are moved out of it.)
# Needs the DNS records for both. Run on the server: sudo bash setup-stages.sh
set -euo pipefail

LIVE=loopcake.stackframeapps.com
QA=loopcake-qa.stackframeapps.com
BASE=/var/www/loopcake
OLD=/var/www/site/loopcake
MAIN=/etc/caddy/Caddyfile
CADDY=/etc/caddy/sites/loopcake.caddy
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
# Legal pages from the earlier place: only those that are not there yet (the current ones may be newer).
for f in "$OLD"/legal/*; do
  if [ -e "$f" ] && [ ! -e "$BASE/legal/${f##*/}" ]; then cp -r "$f" "$BASE/legal/"; fi
done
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

# The Caddyfile: without the two Loopcake blocks (an earlier version of this script put them there), with the import.
NEWMAIN=$(mktemp)
awk -v live="$LIVE {" -v qa="$QA {" '
  $0 == live || $0 == qa { skip = 1 }
  !skip { print }
  skip && /^}/ { skip = 0 }
' "$MAIN" > "$NEWMAIN"
grep -qF "import /etc/caddy/sites/*.caddy" "$NEWMAIN" || printf '\nimport /etc/caddy/sites/*.caddy\n' >> "$NEWMAIN"

install -d -m 755 "$(dirname "$CADDY")"
HAD=
[ -f "$CADDY" ] && { HAD=1; cp "$CADDY" "$CADDY.bak"; }
cp "$MAIN" "$MAIN.before-loopcake"
restore() {
  install -m 644 "$MAIN.before-loopcake" "$MAIN"
  if [ -n "$HAD" ]; then install -m 644 "$CADDY.bak" "$CADDY"; else rm -f "$CADDY"; fi
}
install -m 644 "$NEW" "$CADDY"
install -m 644 "$NEWMAIN" "$MAIN"
rm -f "$NEW" "$NEWMAIN"
caddy validate --config "$MAIN" --adapter caddyfile >/dev/null || { restore; echo "Caddy rejects the configuration as a whole; put back as it was."; exit 1; }
systemctl reload caddy || { restore; systemctl reload caddy || true; echo "Caddy did not reload; configuration put back as it was."; exit 1; }

echo "== Runner: allow jobs to write the stage folders"
if ! grep -q "^container:" "$RUNNER"; then
  printf 'container:\n  valid_volumes:\n    - %s/stages\n' "$BASE" >> "$RUNNER"
  systemctl restart forgejo-runner
fi

echo "Done. https://$LIVE and https://$QA are set up."
