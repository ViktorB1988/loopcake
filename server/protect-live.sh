#!/usr/bin/env bash
# Puts the LIVE site behind the same password as QA, leaving the rest of the web server configuration as it is.
# The cloud service (/api/, it has its own sign-in) and the legal pages stay open. Run on the server:
#   sudo bash protect-live.sh
set -euo pipefail

CADDY=${CADDY:-/etc/caddy/sites/loopcake.caddy}
[ -f "$CADDY" ] || CADDY=/etc/caddy/Caddyfile   # a server where setup-stages.sh has not yet moved the sites out
LIVE=loopcake.stackframeapps.com
QA=loopcake-qa.stackframeapps.com

[ -n "${DRYRUN:-}" ] || [ "$(id -u)" = 0 ] || { echo "Run with sudo."; exit 1; }
NEW=$(mktemp)
# First pass: the password block of QA. Second pass: put it into the LIVE block.
awk -v qa="$QA {" -v live="$LIVE {" '
  NR == FNR {
    if ($0 == qa) inqa = 1
    else if (inqa && /^}/) inqa = 0
    else if (inqa && /^    basic_?auth( |$)/) { directive = $1; inauth = 1 }
    else if (inauth && /^    }/) inauth = 0
    else if (inauth) users = users $0 "\n"
    next
  }
  $0 == live { if (users == "") exit 3; inlive = 1; print; print "    @pages not path /api/* /legal/*"; printf "    %s @pages {\n%s    }\n", directive, users; next }
  inlive && /^}/ { inlive = 0 }
  inlive && /^    basic_?auth/ { exit 4 }
  { print }
' "$CADDY" "$CADDY" > "$NEW" || {
  code=$?; rm -f "$NEW"
  [ $code = 4 ] && { echo "$LIVE has a password already: nothing changed."; exit 0; }
  echo "No password found for $QA: nothing changed."; exit 1
}
grep -q "^$LIVE {" "$NEW" && grep -q "@pages not path /api/\* /legal/\*" "$NEW" || { echo "$LIVE is not in $CADDY: nothing changed."; rm -f "$NEW"; exit 1; }
[ -n "${DRYRUN:-}" ] && { cat "$NEW"; rm -f "$NEW"; exit 0; }

caddy validate --config "$NEW" --adapter caddyfile >/dev/null || { echo "Caddy rejects the new configuration; nothing changed."; exit 1; }
cp "$CADDY" "$CADDY.before-live-password"
install -m 644 "$NEW" "$CADDY"
rm -f "$NEW"
systemctl reload caddy

sleep 2
echo "$LIVE/app/ answers $(curl -s -o /dev/null -w '%{http_code}' "https://$LIVE/app/") (401 = asks for the password)"
echo "$LIVE/api/ping answers $(curl -s -o /dev/null -w '%{http_code}' "https://$LIVE/api/ping") (200 = cloud sync still works)"
