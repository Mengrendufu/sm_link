#!/bin/bash
# Two-endpoint lab: svcL (10.0.0.1) and svcR (10.0.0.2) live in separate net
# namespaces joined by a veth pair, so netem applies to one direction only.
#
#   netns.sh up                          bring the lab up
#   netns.sh impair "loss 20%"           impair local -> remote egress
#   netns.sh impair "loss 20%" "delay 50ms"   both directions
#   netns.sh heal                        drop all netem qdiscs
#   netns.sh down                        stop everything
#
# Rootless: the whole lab lives inside one "unshare -Urmn". No PID namespace
# is created, so nothing here may broadcast a signal.
set -euo pipefail

LOCAL_ADDR="${LOCAL_ADDR:-10.0.0.1}"
REMOTE_ADDR="${REMOTE_ADDR:-10.0.0.2}"
PIDFILE="${PIDFILE:-/tmp/sml_netns.pid}"
UPLOG="${UPLOG:-/tmp/sml_netns.up.log}"

die() { printf 'netns: %s\n' "$*" >&2; exit 1; }

read_pids() {
    [ -f "$PIDFILE" ] || die "not up (run: netns.sh up)"
    read -r PID_L PID_R HOLDER < "$PIDFILE" || true
    [ -n "${PID_L:-}" ] && [ -n "${PID_R:-}" ] && [ -n "${HOLDER:-}" ] \
        || die "bad pidfile $PIDFILE"
}

nsenter_l() { nsenter -t "$PID_L" -U -n --preserve-credentials -- "$@"; }
nsenter_r() { nsenter -t "$PID_R" -U -n --preserve-credentials -- "$@"; }

up() {
    if [ -f "$PIDFILE" ]; then
        read -r l r h < "$PIDFILE" 2>/dev/null || true
        if [ -n "${l:-}" ] && kill -0 "$l" 2>/dev/null \
           && [ -n "${r:-}" ] && kill -0 "$r" 2>/dev/null; then
            printf 'netns: already up (local %s, remote %s)\n' "$l" "$r"
            return 0
        fi
    fi
    rm -f "$PIDFILE"

    setsid unshare -Urmn bash -c "
        set -e
        ip link set lo up
        unshare -n sleep infinity & pidL=\$!
        unshare -n sleep infinity & pidR=\$!
        sleep 0.2
        ip link add vethL type veth peer name vethR
        ip link set vethL netns \$pidL
        ip link set vethR netns \$pidR
        nsenter -t \$pidL -n ip addr add $LOCAL_ADDR/24 dev vethL
        nsenter -t \$pidL -n ip link set vethL up
        nsenter -t \$pidL -n ip link set lo up
        nsenter -t \$pidR -n ip addr add $REMOTE_ADDR/24 dev vethR
        nsenter -t \$pidR -n ip link set vethR up
        nsenter -t \$pidR -n ip link set lo up
        echo \$pidL \$pidR \$\$ > $PIDFILE
        exec sleep infinity
    " > "$UPLOG" 2>&1 &

    local i
    for i in $(seq 1 30); do
        [ -s "$PIDFILE" ] && break
        sleep 0.1
    done
    [ -s "$PIDFILE" ] || { cat "$UPLOG" >&2; die "lab did not come up"; }

    read_pids
    kill -0 "$PID_L" 2>/dev/null || { cat "$UPLOG" >&2; die "local ns died"; }
    kill -0 "$PID_R" 2>/dev/null || { cat "$UPLOG" >&2; die "remote ns died"; }
    printf 'netns: up  local=%s(%s)  remote=%s(%s)\n' \
        "$PID_L" "$LOCAL_ADDR" "$PID_R" "$REMOTE_ADDR"
}

impair() {
    local lq="${1:-}" rq="${2:-}"
    [ -n "$lq" ] || die "usage: netns.sh impair '<qdisc>' ['<qdisc>']"
    read_pids
    # shellcheck disable=SC2086
    nsenter_l tc qdisc replace dev vethL root netem $lq
    if [ -n "$rq" ]; then
        # shellcheck disable=SC2086
        nsenter_r tc qdisc replace dev vethR root netem $rq
    fi
    printf 'netns: impair  L<-"%s"  R<-"%s"\n' "$lq" "${rq:-<none>}"
}

heal() {
    read_pids
    nsenter_l tc qdisc del dev vethL root 2>/dev/null || true
    nsenter_r tc qdisc del dev vethR root 2>/dev/null || true
    printf 'netns: heal\n'
}

down() {
    [ -f "$PIDFILE" ] || { printf 'netns: nothing running\n'; return 0; }
    read_pids
    pkill -f "/build/sml_local\$"  2>/dev/null || true
    pkill -f "/build/sml_remote\$" 2>/dev/null || true
    kill "$PID_L" "$PID_R" "$HOLDER" 2>/dev/null || true
    rm -f "$PIDFILE"
    printf 'netns: down (local %s, remote %s, holder %s)\n' \
        "$PID_L" "$PID_R" "$HOLDER"
}

case "${1:-up}" in
    up)     up ;;
    impair) shift; impair "$@" ;;
    heal)   heal ;;
    down)   down ;;
    *)      die "usage: $0 [up|impair '<q>' ['<q>']|heal|down]" ;;
esac
