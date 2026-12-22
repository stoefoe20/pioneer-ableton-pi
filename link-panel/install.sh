#!/bin/sh
# Install the panel without restarting the bridge. Network changes are opt-in.
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "Use sudo ./link-panel/install.sh" >&2
    exit 1
fi
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$src"
offline=no
hotspot=no
password_option=
dropin=/etc/systemd/system/link-panel.service.d/link-bridge.conf
if [ "$#" -eq 1 ] && [ "$1" = --restore-network ]; then
    if [ -f /etc/systemd/system/link-bridge-network.service ]; then
        systemctl disable link-bridge-network.service
        rm -f "$dropin"
        systemctl daemon-reload
    fi
    echo "Reboot to return to your original NetworkManager profiles."
    exit 0
fi
for option do
    case "$option" in
        --offline) offline=yes ;;
        --hotspot) hotspot=yes ;;
        --set-password) password_option=--set-password; hotspot=yes ;;
        *) echo "Usage: sudo ./link-panel/install.sh [--offline] [--hotspot] [--set-password] | --restore-network" >&2
           exit 1 ;;
    esac
done

packages=
if ! /usr/bin/python3 -c 'from aiohttp import web' 2>/dev/null; then
    packages=python3-aiohttp
fi
if [ "$hotspot" = yes ]; then
    if ! systemctl is-active --quiet NetworkManager.service || ! command -v nmcli >/dev/null; then
        echo "The hotspot requires Raspberry Pi OS with NetworkManager running." >&2
        exit 1
    fi
    command -v dnsmasq >/dev/null || packages="$packages dnsmasq-base"
    command -v nft >/dev/null || packages="$packages nftables"
    command -v iw >/dev/null || packages="$packages iw"
fi
if [ -n "$packages" ]; then
    if [ "$offline" = yes ]; then
        echo "Missing packages for offline installation: $packages" >&2
        exit 1
    fi
    apt-get update
    # The list contains only the fixed package names above.
    DEBIAN_FRONTEND=noninteractive apt-get install -y $packages
fi

if [ "$hotspot" = yes ]; then
    export LC_ALL=C
    dnsmasq --test --conf-file="$src/network/dnsmasq.conf"
    nft --check --file "$src/network/guard.nft"
    if ! raspi-config nonint get_wifi_country >/dev/null; then
        printf 'Wi-Fi country code for the location of this Pi (e.g. NL or BE)  '
        read -r country
        country=$(printf '%s' "$country" | tr '[:lower:]' '[:upper:]')
        case "$country" in
            [A-Z][A-Z]) raspi-config nonint do_wifi_country "$country" ;;
            *) echo "Invalid country code." >&2; exit 1 ;;
        esac
    fi
    if [ "$(nmcli radio wifi)" != enabled ]; then
        nmcli radio wifi on
    fi
    if ! nmcli -g WIFI-PROPERTIES.AP device show wlan0 | grep -qx yes ||
       ! nmcli -g GENERAL.TYPE device show eth0 | grep -qx ethernet; then
        echo "This setup requires eth0 and AP-capable wlan0 managed by NetworkManager." >&2
        exit 1
    fi
    /usr/bin/python3 -B network/configure.py $password_option
    install -d -m 755 /opt/link-panel/network /etc/systemd/system/link-panel.service.d
    install -m 644 network/guard.nft network/dnsmasq.conf /opt/link-panel/network/
    install -m 644 network/*.service /etc/systemd/system/
    install -m 755 network/80-link-bridge /etc/NetworkManager/dispatcher.d/80-link-bridge
    install -m 644 network/link-bridge.conf "$dropin"
elif [ ! -f "$dropin" ]; then
    /usr/bin/python3 -B -c 'from panel import interface_ip; print("Panel URL (private Wi-Fi only)  http://" + interface_ip("wlan0") + ":8080/")' || {
        echo 'Connect wlan0 to a trusted network or use --hotspot.' >&2
        exit 1
    }
fi
install -d -m 755 /opt/link-panel/web
install -m 644 panel.py bridge.py osc.py /opt/link-panel/
install -m 644 web/index.html web/panel.css web/panel.js /opt/link-panel/web/
install -m 644 link-panel.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable link-panel.service
systemctl restart link-panel.service
for attempt in 1 2 3 4 5; do
    sleep 1
    if [ -s /var/lib/link-panel/key ] && systemctl is-active --quiet link-panel.service; then
        if [ "$hotspot" = yes ]; then
            systemctl enable link-bridge-network.service
            echo "Save both codes before reboot. Your current Wi-Fi SSH session will end on reboot."
            echo "Wi-Fi password    sudo cat /etc/link-bridge/wifi-password"
            echo "After reboot, connect to LinkBridge and open http://192.168.77.1:8080/"
        fi
        echo "Panel access code    sudo cat /var/lib/link-panel/key"
        exit 0
    fi
done
echo "Check the panel logs with sudo journalctl -u link-panel.service -b -n 30" >&2
exit 1
