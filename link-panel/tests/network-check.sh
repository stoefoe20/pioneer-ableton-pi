#!/bin/sh
# CI only. Run inside a fresh, disconnected Debian container with NET_ADMIN.
set -eu
test -e /.dockerenv && test ! -e /sys/class/net/eth0 || exit 1
export LC_ALL=C
nmcli --version
install -Dm755 network/80-link-bridge /etc/NetworkManager/dispatcher.d/80-link-bridge
install -Dm644 network/link-bridge.conf /etc/systemd/system/link-panel.service.d/link-bridge.conf
install -m644 network/*.service link-panel.service /etc/systemd/system/
systemctl enable link-bridge-network.service
systemd-analyze verify link-panel.service network/*.service
python3 -B network/configure.py
python3 -B - <<'PY'
from configparser import ConfigParser
from network.configure import CONFIG, AP_UUID, ETH_UUID

def read(name, uuid):
    cfg = ConfigParser()
    cfg.read(CONFIG / (name + ".nmconnection"))
    assert cfg["connection"]["uuid"] == uuid
    assert cfg["connection"]["autoconnect-priority"] == "999"
    return cfg

wifi, eth = read("wifi", AP_UUID), read("ethernet", ETH_UUID)
assert wifi["wifi"]["mode"] == "ap" and wifi["wifi"]["ssid"] == "LinkBridge"
assert wifi["wifi-security"]["psk"] == (CONFIG / "wifi-password").read_text().strip()
assert wifi["ipv4"]["method"] == "manual" and wifi["ipv4"]["address1"].startswith("192.168.77.1/24")
assert eth["ipv4"]["method"] == "auto" and "link-local" in eth["ipv4"]
PY
nft -c -f network/guard.nft
nft -f network/guard.nft
nft -f network/guard.nft
dnsmasq --test --conf-file=network/dnsmasq.conf
ip link add wlan0 type veth peer name phone
ip link add eth0 type veth peer name player
for device in wlan0 phone eth0 player; do ip link set "$device" up; done
ip addr add 192.168.77.1/24 dev wlan0
ip addr add 169.254.10.20/16 dev eth0
mkdir -p /run/link-bridge-dhcp
dnsmasq --keep-in-foreground --conf-file=network/dnsmasq.conf --pid-file= &
dhcp=$!
trap 'kill "$dhcp" 2>/dev/null || true' EXIT
sleep 1
cat >/tmp/lease <<'END'
#!/bin/sh
if [ "$1" = bound ]; then echo "$ip|$router|$dns" >"/tmp/$interface.ip"; fi
END
chmod +x /tmp/lease
busybox udhcpc -f -q -n -t 3 -T 2 -i phone -s /tmp/lease
grep -Ex '192\.168\.77\.([2-7][0-9]|80)\|\|' /tmp/phone.ip
if busybox udhcpc -f -q -n -t 2 -T 1 -i player -s /tmp/lease; then
    echo "Unexpected lease on the DJ side" >&2
    exit 1
fi
kill -0 "$dhcp"
test ! -e /tmp/player.ip
echo "Only the phone obtained a lease, without gateway or DNS."
# Bring up a real NetworkManager on a fresh Ethernet pair with no DHCP server.
ip link del eth0
ip link add eth0 type veth peer name deck
ip link set deck up
mkdir -p /etc/NetworkManager/conf.d
printf '[keyfile]\nunmanaged-devices=interface-name:deck;interface-name:phone;interface-name:wlan0\n' >/etc/NetworkManager/conf.d/test.conf
mkdir -p /run/dbus /run/NetworkManager/system-connections
dbus-uuidgen --ensure
dbus-daemon --system --fork
install -m 600 /etc/link-bridge/ethernet.nmconnection /run/NetworkManager/system-connections/
NetworkManager --no-daemon --log-level=WARN &
nm=$!
trap 'kill "$nm" "$dhcp" 2>/dev/null || true' EXIT
for n in $(seq 1 25); do
    if ip -4 -o addr show dev eth0 | grep -q 'inet 169\.254\.'; then break; fi
    sleep 1
done
nmcli device status
ip -4 -o addr show dev eth0 | grep 'inet 169\.254\.'
nmcli -g GENERAL.CONNECTION device show eth0 | grep -Fx link-bridge-ethernet
echo "Ethernet acquired a link-local address without a DHCP server."

# Simulate a router joining the already active offline DJ network.
ip addr add 10.60.0.1/24 dev deck
dnsmasq --keep-in-foreground --conf-file=/dev/null --pid-file= --port=0 \
    --interface=deck --bind-dynamic --dhcp-leasefile=/tmp/router.leases \
    --dhcp-range=10.60.0.20,10.60.0.29,255.255.255.0,12h --dhcp-option=3 --dhcp-option=6 &
router=$!
trap 'kill "$nm" "$dhcp" "$router" 2>/dev/null || true' EXIT
for n in $(seq 1 50); do
    if ip -4 -o addr show dev eth0 | grep -q 'inet 10\.60\.0\.2'; then break; fi
    sleep 1
done
ip -4 -o addr show dev eth0 | grep 'inet 10\.60\.0\.2'
echo "Ethernet obtained a lease from the new router without a reboot."
