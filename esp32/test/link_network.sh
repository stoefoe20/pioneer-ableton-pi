#!/bin/sh
# CI: two isolated interfaces connected only to each other.
set -eu
a="link-a-$$"
b="link-b-$$"
trap 'sudo ip netns del "$a"; sudo ip netns del "$b"' EXIT
sudo ip netns add "$a"
sudo ip netns add "$b"
sudo ip -n "$a" link add eth0 type veth peer name eth0 netns "$b"
peer() {
    sudo ip -n "$1" link set eth0 addrgenmode none
    sudo ip -n "$1" addr add "$2/16" dev eth0
    sudo ip -n "$1" link set eth0 up
    sudo ip netns exec "$1" runuser -u "$(id -un)" -- "$RUNNER_TEMP/link-peer" "$2"
}
peer "$a" 169.254.8.202 &
pid=$!
peer "$b" 169.254.40.10
wait "$pid"
