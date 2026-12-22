"""Prepare private NetworkManager keyfiles without changing active connections."""
import argparse
import getpass
import ipaddress
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import tempfile

CONFIG = Path("/etc/link-bridge")
SUBNET = ipaddress.ip_network("192.168.77.0/24")
AP_UUID = "873b290e-11f0-40b8-a4a0-9587c755ff61"
ETH_UUID = "793712d6-4d40-4f15-9347-931118cd6ad1"


def check_overlap(devices):
    for device in devices:
        if device["ifname"] == "wlan0":
            continue
        for address in device["addr_info"]:
            net = ipaddress.ip_network((address["local"], address["prefixlen"]), strict=False)
            if net.overlaps(SUBNET):
                raise ValueError(f"{SUBNET} is al in gebruik op {device['ifname']}.")


def read_password(path, change):
    if change:
        if not sys.stdin.isatty():
            raise ValueError("Gebruik --set-password in een interactieve terminal.")
        password = getpass.getpass("Nieuw wifi-wachtwoord (12-63 tekens)  ")
        if password != getpass.getpass("Herhaal het wachtwoord  "):
            raise ValueError("De wachtwoorden verschillen.")
    elif path.exists():
        password = path.read_text().rstrip("\n")
    else:
        password = secrets.token_urlsafe(18)
    if not re.fullmatch(r"[a-zA-Z0-9._@!+-]{12,63}", password):
        raise ValueError("Gebruik 12-63 letters, cijfers of . _ @ ! + - voor wifi.")
    return password


def keyfile(kind, interface, name, uuid, *settings):
    # The real PSK must never appear in ps, command histories or error messages.
    return subprocess.check_output([
        "nmcli", "--offline", "connection", "add",
        "type", kind, "ifname", interface, "con-name", name, "connection.uuid", uuid,
        "connection.autoconnect", "yes", "connection.autoconnect-priority", "999",
        "connection.autoconnect-retries", "0", *settings], text=True)


def profiles(version, password):
    if version < (1, 42):
        raise ValueError("Gebruik Raspberry Pi OS met NetworkManager 1.42 of nieuwer.")
    wifi = keyfile("wifi", "wlan0", "link-bridge-ap", AP_UUID,
                   "ssid", "LinkBridge", "wifi.mode", "ap", "wifi.band", "bg",
                   "wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.proto", "rsn",
                   "wifi-sec.psk", "LinkBridgePlaceholder",
                   "ipv4.method", "manual", "ipv4.addresses", "192.168.77.1/24",
                   "ipv4.link-local", "disabled", "ipv4.never-default", "yes",
                   "ipv6.method", "disabled")
    if "psk=LinkBridgePlaceholder\n" not in wifi or AP_UUID not in wifi:
        raise ValueError("Ongeldig hotspotprofiel.")
    # Keep DHCP looking for a server even during an entirely offline set.
    ethernet = keyfile("ethernet", "eth0", "link-bridge-ethernet", ETH_UUID,
                       "ipv4.method", "auto", "ipv4.dhcp-timeout", "2147483647",
                       "ipv4.link-local", "fallback" if version >= (1, 52) else "enabled",
                       "ipv4.may-fail", "yes", "ipv6.method", "link-local")
    return wifi.replace("psk=LinkBridgePlaceholder\n", f"psk={password}\n"), ethernet


def save(path, data):
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    os.replace(tmp.name, path)


def configure(directory, change=False):
    version_text = subprocess.check_output(["nmcli", "--version"], text=True)
    match = re.search(r"(\d+)\.(\d+)", version_text)
    if not match:
        raise ValueError("Onbekende NetworkManager-versie.")
    version = tuple(map(int, match.groups()))
    check_overlap(json.loads(subprocess.check_output(["ip", "-j", "-4", "addr", "show"])))
    directory.mkdir(mode=0o700, exist_ok=True)
    password = read_password(directory / "wifi-password", change)
    wifi, ethernet = profiles(version, password)
    save(directory / "wifi.nmconnection", wifi)
    save(directory / "ethernet.nmconnection", ethernet)
    save(directory / "wifi-password", password + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--set-password", action="store_true")
    args = parser.parse_args()
    try:
        configure(CONFIG, args.set_password)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Netwerkconfiguratie mislukt. {exc}")
