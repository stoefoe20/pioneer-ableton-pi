#!/bin/sh
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this installer with sudo: sudo ./install.sh" >&2
    exit 1
fi

architecture=$(dpkg --print-architecture)
if [ "$architecture" != "armhf" ]; then
    echo "Unsupported architecture: $architecture (requires 32-bit Raspberry Pi OS / armhf)." >&2
    exit 1
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
jar_url=https://github.com/Deep-Symmetry/open-beat-control/releases/download/v0.1.1/open-beat-control-0.1.1.jar
jar_sha256=76affbdfdfa3bbb8e6c042186b77716202824a4452b95815f646a02a6c095666
downloaded_jar=$(mktemp)
trap 'rm -f "$downloaded_jar"' 0 HUP INT TERM

apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y ca-certificates curl default-jre-headless

curl --fail --location --silent --show-error "$jar_url" --output "$downloaded_jar"
printf '%s  %s\n' "$jar_sha256" "$downloaded_jar" | sha256sum --check --status || {
    echo "SHA-256 verification failed for the downloaded upstream JAR." >&2
    exit 1
}

install -d -m 755 /opt/beat-link-pi
install -m 644 "$downloaded_jar" /opt/beat-link-pi/open-beat-control.jar
install -m 644 "$script_dir/src/open_beat_control/core.clj" /opt/beat-link-pi/core.clj
install -m 644 "$script_dir/start.clj" /opt/beat-link-pi/start.clj
install -m 644 "$script_dir/beat-link-pi.service" /etc/systemd/system/beat-link-pi.service

systemctl daemon-reload
systemctl enable beat-link-pi.service
systemctl restart beat-link-pi.service

echo "Installed. Check status with: systemctl status beat-link-pi.service"
