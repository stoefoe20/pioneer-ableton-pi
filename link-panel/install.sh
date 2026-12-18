#!/bin/sh
# Install only the web panel. Do not edit the network or restart the bridge.
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "Use sudo ./link-panel/install.sh" >&2
    exit 1
fi
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ "$#" -gt 1 ] || { [ "$#" -eq 1 ] && [ "$1" != "--offline" ]; }; then
    echo "Usage: sudo ./link-panel/install.sh [--offline]" >&2
    exit 1
fi
if ! /usr/bin/python3 -c 'from aiohttp import web' 2>/dev/null; then
    if [ "$#" -eq 1 ]; then
        echo "Offline panel updates require python3-aiohttp to be installed already." >&2
        exit 1
    fi
    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install -y python3-aiohttp
fi
cd "$src"
/usr/bin/python3 -B -c 'from panel import interface_ip; print("Panel URL (private Wi-Fi only)  http://" + interface_ip("wlan0") + ":8080/")' || {
    echo 'Connect wlan0 to a trusted private network before installing the panel.' >&2
    exit 1
}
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
        echo "Panel started. Read the access code with sudo cat /var/lib/link-panel/key"
        exit 0
    fi
done
echo "Check the panel logs with sudo journalctl -u link-panel.service -b -n 30" >&2
exit 1
