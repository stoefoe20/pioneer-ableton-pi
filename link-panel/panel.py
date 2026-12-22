"""Small LAN-only controller. Run 'python3 panel.py --help' on the Pi."""
import argparse
import asyncio
import ipaddress
import json
import os
from pathlib import Path
import secrets
import socket
import ssl
import struct
import sys
import time

from aiohttp import web
from bridge import Bridge

ROOT = Path(__file__).resolve().parent


def key_file():
    # systemd manages a private, persistent directory for the dynamic user.
    if "STATE_DIRECTORY" in os.environ:
        return Path(os.environ["STATE_DIRECTORY"]) / "key"
    return Path.home() / ".config" / "link-panel" / "key"


def get_key(path):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    try:
        fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    except FileExistsError:
        pass
    else:
        with os.fdopen(fd, "w") as key_file:
            key_file.write(secrets.token_urlsafe(16) + "\n")
    if path.is_symlink() or path.stat().st_mode & 0o077:
        raise ValueError(f"Controleer de rechten van {path} (0600).")
    key = path.read_text().strip()
    if not key.isascii() or not key.isprintable() or len(key) < 16:
        raise ValueError(f"Ongeldige sleutel in {path}.")
    return key


def interface_ip(interface):
    import fcntl  # SIOCGIFADDR on Raspberry Pi OS
    if not 1 <= len(interface.encode()) <= 15:
        raise ValueError("Ongeldige interfacenaam.")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        result = fcntl.ioctl(sock.fileno(), 0x8915, struct.pack("256s", interface.encode()))
    return socket.inet_ntoa(result[20:24])


def ethernet_status():
    try:
        if Path("/sys/class/net/eth0/carrier").read_text().strip() != "1":
            return {"state": "no-carrier", "ip": None}
    except FileNotFoundError:
        return {"state": "missing", "ip": None}
    except OSError:
        return {"state": "unavailable", "ip": None}
    try:
        ip = interface_ip("eth0")
    except OSError:
        return {"state": "waiting", "ip": None}
    state = "link-local" if ipaddress.IPv4Address(ip).is_link_local else "addressed"
    return {"state": state, "ip": ip}


def wifi_address(interface, required):
    # During installation the Pi can still be on its old Wi-Fi network.
    while True:
        try:
            ip = interface_ip(interface)
            if not required or ip == required:
                return ip
        except OSError:
            pass
        time.sleep(2)


async def watch_address(interface, host):
    """Stop the HTTP listener if the Wi-Fi lease changes. systemd rebinds it."""
    while True:
        await asyncio.sleep(10)
        try:
            if interface_ip(interface) == host:
                continue
        except OSError:
            pass
        print("Wifi-adres gewijzigd. Het paneel wordt gestopt.", flush=True)
        raise web.GracefulExit()


def create_app(bridge, key, interface=None, host=None):
    @web.middleware
    async def guard(request, handler):
        if request.path.startswith("/api/"):
            token = request.headers.get("Authorization", "").encode()
            if not secrets.compare_digest(token, ("Bearer " + key).encode()):
                return web.json_response({"error": "Controleer je toegangscode."}, status=401)
        response = await handler(request)
        response.headers.update({
            "Cache-Control": "no-store",
            "X-Content-Type-Options": "nosniff",
            "Referrer-Policy": "no-referrer",
            "Content-Security-Policy": "default-src 'self'; frame-ancestors 'none'; "
                                       "object-src 'none'; base-uri 'none'; form-action 'none'",
        })
        return response

    async def lifetime(app):
        await bridge.start()
        watcher = asyncio.create_task(watch_address(interface, host)) if interface else None
        try:
            yield
        finally:
            if watcher:
                watcher.cancel()
                await asyncio.gather(watcher, return_exceptions=True)
            await bridge.stop()

    async def status(request):
        return web.json_response({**bridge.snapshot(), "ethernet": ethernet_status()})

    async def control(request):
        if request.content_type != "application/json":
            return web.json_response({"error": "JSON vereist."}, status=415)
        try:
            data = json.loads(await request.read())
        except (ValueError, RecursionError):
            return web.json_response({"error": "Ongeldige JSON."}, status=400)
        try:
            bridge.control(data)
        except ValueError as exc:
            return web.json_response({"error": str(exc)}, status=400)
        except ConnectionError as exc:
            return web.json_response({"error": str(exc)}, status=503)
        return web.json_response({"sent": True}, status=202)

    async def asset(request):
        return web.FileResponse(ROOT / "web" / (request.path[1:] or "index.html"))

    app = web.Application(middlewares=[guard], client_max_size=1024)
    app.cleanup_ctx.append(lifetime)
    for path in ("/", "/panel.js", "/panel.css"):
        app.router.add_get(path, asset)
    app.router.add_get("/api/status", status)
    app.router.add_post("/api/control", control)
    return app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    network = parser.add_mutually_exclusive_group()
    network.add_argument("--bind", default="127.0.0.1", help="Lokaal IPv4-adres")
    network.add_argument("--wifi", metavar="INTERFACE", help="Gebruik het huidige IPv4-adres, bv. wlan0")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--osc-port", type=int, default=17002)
    parser.add_argument("--source", type=int, default=17010, help="UDP-bronpoort. Antwoorden op bronpoort + 1")
    parser.add_argument("--carabiner", type=int, default=17000)
    parser.add_argument("--alignment", choices=["obc-0.1.1", "guide"], default="obc-0.1.1")
    parser.add_argument("--cert", help="TLS-certificaat in PEM-formaat")
    parser.add_argument("--private-key", help="Bijbehorende privésleutel in PEM-formaat")
    parser.add_argument("--show-key", action="store_true", help="Toon de toegangscode en sluit af")
    args = parser.parse_args()
    key = get_key(key_file())
    if args.show_key:
        print(key)
        return
    host = wifi_address(args.wifi, os.getenv("LINK_PANEL_REQUIRED_IP")) if args.wifi else args.bind
    address = ipaddress.IPv4Address(host)
    if not address.is_private or address.is_unspecified or address.is_multicast or address.is_reserved:
        parser.error("Kies één lokaal IPv4-adres.")
    ports = [args.port, args.osc_port, args.source, args.source + 1, args.carabiner]
    if not all(1 <= port <= 65535 for port in ports) or args.osc_port in ports[2:4]:
        parser.error("Controleer de poortnummers en kies aparte OSC-poorten.")
    tls = None
    if args.cert or args.private_key:
        if not (args.cert and args.private_key):
            parser.error("Gebruik --cert en --private-key samen.")
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(args.cert, args.private_key)
    if sys.stdout.isatty():
        print(f"Toegangscode  {key}")
    bridge = Bridge(args.osc_port, args.source, args.carabiner, args.alignment)
    web.run_app(create_app(bridge, key, args.wifi, host), host=host, port=args.port,
                ssl_context=tls, access_log=None)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as exc:
        sys.exit(f"Starten mislukt. {exc}")
