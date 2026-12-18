"""Monitor a local OBC + Carabiner installation. Never schedule beats here."""
import asyncio
import math
import re
import struct
import time

import osc

LOCAL = "127.0.0.1"
POLL = 2
STALE = 3 * POLL + 0.5
STREAMS = ("/devices", "/beats", "/synced", "/tempos", "/master")
MASTER_PHASES = ("waiting", "held", "settling", "queued", "free", "requesting", "failed")


def tempo(value):
    return type(value) in (float, int) and math.isfinite(value) and 0 < value < 1000


def parse_status(line):
    """Read the fields we need from a Carabiner EDN status line."""
    if not line.startswith("status "):
        return None
    bpm = re.search(r":bpm\s+([\d.]+)(?=[\s,}])", line)
    peers = re.search(r":peers\s+(\d+)(?=[\s,}])", line)
    if bpm and peers and tempo(float(bpm[1])):
        return {"bpm": float(bpm[1]), "peers": int(peers[1])}
    return None


class Bridge(asyncio.DatagramProtocol):
    def __init__(self, osc_port=17002, source=17010, carabiner=17000,
                 alignment="obc-0.1.1", clock=time.monotonic):
        self.target = (LOCAL, osc_port)
        self.source = source
        self.carabiner = carabiner
        self.alignment = alignment
        self.clock = clock
        self.players = {}
        self.master = None
        self.master_lock = None
        self.last_lock = -math.inf
        self.last_obc = self.last_link = self.last_error = -math.inf
        self.link = self.error = None
        self.sent = {}
        self.tasks = []

    async def start(self):
        loop = asyncio.get_running_loop()
        # OBC uses the sender's port + 1 as the default response port.
        self.rx, _ = await loop.create_datagram_endpoint(
            lambda: self, local_addr=(LOCAL, self.source + 1))
        try:
            self.tx, _ = await loop.create_datagram_endpoint(
                asyncio.DatagramProtocol, local_addr=(LOCAL, self.source))
        except BaseException:
            self.rx.close()
            raise
        self.tasks = [asyncio.create_task(task()) for task in
                      (self.poll, self.monitor_link, self.monitor_master)]

    async def stop(self):
        for task in self.tasks:
            task.cancel()
        await asyncio.gather(*self.tasks, return_exceptions=True)
        for path in STREAMS:
            self.send(path, "stop")
        self.tx.close()
        self.rx.close()

    def send(self, *args):
        self.tx.sendto(osc.message(*args), self.target)

    async def poll(self):
        refresh_at = 0
        while True:
            self.expire()
            if self.clock() >= refresh_at or not self.online():
                for path in STREAMS:
                    self.send(path, "stream")
                refresh_at = self.clock() + 30
            else:
                # /master always returns a reply, even for an empty network.
                for path in ("/master", "/devices", "/synced", "/tempos"):
                    self.send(path, "list")
                # A short OBC restart can preserve our heartbeat but lose streams.
                if self.players and all(self.clock() - p.get("beat_at", -math.inf) > POLL
                                        for p in self.players.values()):
                    self.send("/beats", "stream")
            await asyncio.sleep(POLL)

    async def monitor_master(self):
        # The bridge supervises handoffs even when this panel is stopped.
        while True:
            self.send("/pi/master", "status")
            await asyncio.sleep(.4 if self.master_lock else POLL)

    async def monitor_link(self):
        """One persistent, read-only client. Never push tempo or transport changes."""
        while True:
            writer = None
            try:
                reader, writer = await asyncio.wait_for(
                    asyncio.open_connection(LOCAL, self.carabiner, limit=4096), 2)
                # Carabiner also pushes unsolicited changes. Always drain them.
                deadline = self.clock() + STALE
                while self.clock() < deadline:
                    try:
                        data = await asyncio.wait_for(reader.readline(), POLL)
                    except asyncio.TimeoutError:
                        writer.write(b"status\n")
                        await writer.drain()
                        continue
                    if not data:
                        break
                    status = parse_status(data.decode("ascii"))
                    if status:
                        self.link, self.last_link = status, self.clock()
                        deadline = self.last_link + STALE
            except (OSError, ValueError, asyncio.TimeoutError):
                pass
            finally:
                self.link = None
                if writer:
                    writer.close()
            await asyncio.sleep(POLL)

    def datagram_received(self, data, address):
        if address[0] != LOCAL or len(data) > 4096:
            return
        try:
            self.receive(*osc.decode(data))
        except (ValueError, struct.error):
            return

    def receive(self, path, args):
        now = self.clock()
        n = args[0] if args and type(args[0]) is int else None
        if path == "/pi/master" and len(args) == 5:
            enabled, pi, owner, phase, attempts = args
            if (n not in (0, 1) or type(pi) is not int or not 0 <= pi <= 4
                    or type(owner) is not int or not 0 <= owner <= 127
                    or phase not in MASTER_PHASES
                    or type(attempts) is not int or not 0 <= attempts <= 3):
                return
            self.master_lock = dict(enabled=bool(enabled), pi=pi or None, owner=owner or None,
                                    phase=phase, attempts=attempts)
            self.last_lock = now
        elif path == "/master/none" and not args:
            self.master = None
        elif path == "/master/player" and n and 1 <= n <= 127:
            self.master = n
        elif path == "/device/found" and n and 1 <= n <= 127 and len(args) == 3:
            if not all(isinstance(s, str) for s in args[1:]):
                return
            name, ip = args[1:]
            if not name.upper().startswith(("CDJ", "XDJ", "DJS", "TORAIZ", "SP-16")):
                return
            deck = self.players.get(n, {})
            if deck.get("ip") != ip or deck.get("name") != name:
                deck = {"id": n, "name": name[:48], "ip": ip, "sync": None, "bpm": None}
            deck["seen"] = now
            self.players[n] = deck
        elif path == "/device/lost" and n in self.players:
            del self.players[n]
        elif path == "/beat" and n in self.players and len(args) == 5:
            _, beat, bpm, _, _ = args
            if type(beat) is int and 1 <= beat <= 4 and tempo(bpm):
                self.players[n].update(beat=beat, beat_at=now, bpm=bpm)
        elif re.fullmatch(r"/(tempo|sync)/[0-9]{1,3}", path) and len(args) == 1:
            deck = self.players.get(int(path.split("/")[-1]))
            if not deck:
                return
            if path.startswith("/sync/") and n in (0, 1):
                deck["sync"] = bool(n)
            elif path.startswith("/tempo/") and tempo(args[0]):
                deck["bpm"] = args[0]
        elif path == "/error" and args:
            self.error = " ".join(map(str, args))[:200]
            self.last_error = now
        else:
            return
        self.last_obc = now

    def online(self):
        return self.clock() - self.last_obc < STALE

    def expire(self):
        now = self.clock()
        if now - self.last_lock >= 2:
            self.master_lock = None
        if not self.online():
            self.master = None
            self.sent.clear()
            self.players.clear()
        for n, deck in list(self.players.items()):
            if now - deck["seen"] >= STALE:
                del self.players[n]
        if now - self.last_link >= STALE:
            self.link = None
        if now - self.last_error >= 12:
            self.error = None

    def snapshot(self):
        self.expire()
        decks = []
        for n, deck in sorted(self.players.items()):
            item = {key: deck[key] for key in ("id", "name", "bpm", "sync")}
            fresh = self.clock() - deck.get("beat_at", -math.inf) < 1.8
            item["beat"] = deck.get("beat") if fresh else None
            decks.append(item)
        owner = self.master_lock["owner"] if self.master_lock else self.master
        return dict(obc=self.online(), link=self.link, master=owner, master_lock=self.master_lock,
                    players=decks, sent=dict(self.sent), error=self.error)

    def control(self, data):
        """Validate a complete request before emitting any packet."""
        self.expire()
        if not isinstance(data, dict) or not data:
            raise ValueError("Lege of ongeldige opdracht.")
        if not self.online():
            raise ConnectionError("Open Beat Control is niet bereikbaar.")
        if data.keys() in ({"master_lock"}, {"reclaim"}):
            if "master_lock" in data and type(data["master_lock"]) is bool:
                command = "lock" if data["master_lock"] else "unlock"
            elif data.get("reclaim") is True:
                command = "reclaim"
            else:
                raise ValueError("Ongeldige masteropdracht.")
            status = self.master_lock
            if not status:
                raise ConnectionError("De bridge meldt geen actuele masterstatus.")
            if command == "reclaim" and (not self.link or not self.link["peers"]
                                         or status["phase"] not in ("free", "failed")):
                raise ConnectionError("Terugvragen kan nu niet. Controleer de masterstatus.")
            self.send("/pi/master", command)
            return
        if data.keys() == {"player", "sync"}:
            n, enabled = data["player"], data["sync"]
            if (type(n) is not int or n not in range(1, 4) or n not in self.players
                    or type(enabled) is not bool or self.players[n]["sync"] is None):
                raise ValueError("Ongeldige opdracht of speler niet beschikbaar.")
            self.send("/set-sync", n if enabled else -n)
            return
        if not data.keys() <= {"mode", "latency"}:
            raise ValueError("Onbekende instelling.")
        if "mode" in data and data["mode"] not in ("beat", "bar"):
            raise ValueError("Kies beat of maat.")
        if "latency" in data and (type(data["latency"]) is not int
                                  or not 0 <= data["latency"] <= 500):
            raise ValueError("Kies een geheel getal van 0 tot 500 ms.")
        if not self.link:
            raise ConnectionError("Carabiner is niet bereikbaar.")
        if "mode" in data:
            # OBC v0.1.1 passes this straight to set-sync-bars, unlike its guide.
            flag = data["mode"] == ("bar" if self.alignment == "obc-0.1.1" else "beat")
            self.send("/set-carabiner", "beat-align", int(flag))
        if "latency" in data:
            self.send("/set-carabiner", "latency", data["latency"])
        self.sent.update(data)
