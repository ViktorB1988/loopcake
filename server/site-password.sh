#!/usr/bin/env bash
# Changes the password of the Loopcake websites (QA, and LIVE when it is protected). User names and everything else in
# the web server configuration stay. Run on the server:  sudo bash site-password.sh
set -euo pipefail

CADDY=${CADDY:-/etc/caddy/sites/loopcake.caddy}
[ -f "$CADDY" ] || CADDY=/etc/caddy/Caddyfile   # a server where setup-stages.sh has not yet moved the sites out
[ -n "${DRYRUN:-}" ] || [ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }

read -rsp "New password for the Loopcake sites: " PASS; echo
read -rsp "Repeat the password: " PASS2; echo
[ -n "$PASS" ] && [ "$PASS" = "$PASS2" ] || { echo "Passwords are empty or differ: nothing changed."; exit 1; }
if [ -n "${DRYRUN:-}" ]; then HASH='$2a$14$dry.run/hash'; else HASH=$(printf '%s\n' "$PASS" | caddy hash-password); fi
unset PASS PASS2

NEW=$(mktemp)
# Only the user lines inside a password block of one of the two Loopcake sites.
HASH="$HASH" awk '
  /^loopcake(-qa)?\.stackframeapps\.com \{/ { ours = 1 }
  ours && /^}/ { ours = 0 }
  inauth && /^    }/ { inauth = 0 }
  inauth && NF == 2 { $0 = "        " $1 " " ENVIRON["HASH"]; changed++ }
  ours && /^    basic_?auth( |$)/ { inauth = 1 }
  { print }
  END { if (!changed) exit 3; print changed > "/dev/stderr" }
' "$CADDY" > "$NEW" 2> "$NEW.count" || { rm -f "$NEW" "$NEW.count"; echo "No password found for the Loopcake sites: nothing changed."; exit 1; }
COUNT=$(cat "$NEW.count"); rm -f "$NEW.count"
[ -n "${DRYRUN:-}" ] && { cat "$NEW"; rm -f "$NEW"; exit 0; }

caddy validate --config "$NEW" --adapter caddyfile >/dev/null || { echo "Caddy rejects the new configuration; nothing changed."; rm -f "$NEW"; exit 1; }
cp "$CADDY" "$CADDY.before-password-change"
install -m 644 "$NEW" "$CADDY"
rm -f "$NEW"
systemctl reload caddy
echo "Password changed for $COUNT site(s)."
