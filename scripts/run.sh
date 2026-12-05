#!/bin/bash
# Run one endpoint inside its own side of the lab.
#
#   run.sh local     -> svcL, 10.0.0.1
#   run.sh remote    -> svcR, 10.0.0.2
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PIDFILE="${PIDFILE:-/tmp/sml_netns.pid}"

die() { printf 'run: %s\n' "$*" >&2; exit 1; }

case "${1:-}" in
    local)  BIN="$ROOT/build/sml_local";  NS=local  ;;
    remote) BIN="$ROOT/build/sml_remote"; NS=remote ;;
    *)      die "usage: $0 local|remote" ;;
esac

[ -x "$BIN" ]     || die "missing $BIN (run build.sh first)"
[ -f "$PIDFILE" ] || die "no lab, run netns.sh up first"

read -r PID_L PID_R HOLDER < "$PIDFILE" || die "bad pidfile $PIDFILE"

if [ "$NS" = local ]; then
    NS_PID="${PID_L:-}"
else
    NS_PID="${PID_R:-}"
fi
[ -n "$NS_PID" ] || die "bad pidfile $PIDFILE"
kill -0 "$NS_PID" 2>/dev/null || die "namespace pid $NS_PID is gone"

exec nsenter -t "$NS_PID" -U -n --preserve-credentials -- "$BIN"
