#!/bin/sh
# SPDX-License-Identifier: WTFPL
# Peer-link lab: two network namespaces over a veth pair, netem on each
# egress. Rootless path: run inside "unshare -Urmn"; with sudo drop the
# UNSHARE line and run the subcommands directly.
#
#   netlab.sh up                 create svcL/svcR + veth pair + addresses
#   netlab.sh impair <qdisc>     e.g. "loss 30%" applied to svcL egress;
#                                pass a second spec for svcR egress
#   netlab.sh heal               remove all netem qdiscs
#   netlab.sh run <L> <R>        exec binaries: L inside svcL, R inside svcR
#   netlab.sh down               delete the namespaces
set -eu
NS="ip netns"

case "${1:-}" in
up)
    $NS add svcL; $NS add svcR
    ip link add vethL type veth peer name vethR
    ip link set vethL netns svcL
    ip link set vethR netns svcR
    $NS exec svcL ip addr add 10.0.0.1/24 dev vethL
    $NS exec svcR ip addr add 10.0.0.2/24 dev vethR
    $NS exec svcL ip link set vethL up
    $NS exec svcR ip link set vethR up
    $NS exec svcL ip link set lo up
    $NS exec svcR ip link set lo up
    ;;
impair)
    if [ $# -ge 2 ]; then
        $NS exec svcL tc qdisc replace dev vethL root netem $2
    fi
    if [ $# -ge 3 ]; then
        $NS exec svcR tc qdisc replace dev vethR root netem $3
    fi
    ;;
heal)
    $NS exec svcL tc qdisc del dev vethL root 2>/dev/null || true
    $NS exec svcR tc qdisc del dev vethR root 2>/dev/null || true
    ;;
run)
    [ $# -ge 3 ]
    $NS exec svcR "$3" &
    RPID=$!
    $NS exec svcL "$2" &
    LPID=$!
    trap 'kill $LPID $RPID 2>/dev/null' INT TERM
    wait
    ;;
down)
    $NS del svcL; $NS del svcR
    ;;
*)
    sed -n '2,14p' "$0"; exit 1 ;;
esac
