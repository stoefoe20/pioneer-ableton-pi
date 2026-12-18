"""Run from link-panel with python3 -m unittest discover -s tests -v."""
import asyncio
from pathlib import Path
import socket
import struct
import tempfile
import unittest

from aiohttp.test_utils import TestClient, TestServer

from bridge import Bridge, LOCAL, STALE, parse_status
import osc
import panel


class OscTests(unittest.TestCase):
    def test_wire_format(self):
        self.assertEqual(osc.message("/set-sync", -1), b"/set-sync\0\0\0,i\0\0\xff\xff\xff\xff")
        self.assertEqual(osc.message("/master", "stream"), b"/master\0,s\0\0stream\0\0")
        raw = b"/beat\0\0\0,iifff\0\0" + struct.pack(">iifff", 1, 3, 125.5, 125.5, 1)
        self.assertEqual(osc.decode(raw), ("/beat", [1, 3, 125.5, 125.5, 1.0]))

    def test_osc_rejects_bad_packets(self):
        for raw in [b"bad", b"/path\0\0\0,q\0\0", b"/a\0\0,s\0\0x\0", b"/a\0\0,i\0\0", b"\xff\0\0\0"]:
            with self.assertRaises((ValueError, struct.error)):
                osc.decode(raw)

    def test_carabiner_status(self):
        self.assertEqual(parse_status("status { :peers 2 :bpm 128.250 :beat 3.2 }\n"),
                         {"peers": 2, "bpm": 128.25})
        self.assertIsNone(parse_status("beat-at-time { :bpm 120 :peers 1 }"))
        self.assertIsNone(parse_status("status { :bpm NaN :peers 0 }"))


class BridgeTests(unittest.TestCase):
    def setUp(self):
        self.now = 0
        self.commands = []
        self.bridge = Bridge(clock=lambda: self.now)
        self.bridge.send = lambda *fields: self.commands.append(fields)
        self.bridge.receive("/device/found", [1, "DJS-1000", "169.254.1.1"])
        self.bridge.receive("/sync/1", [1])
        self.bridge.link = {"peers": 1, "bpm": 128}
        self.bridge.last_link = self.now

    def test_production_mapping_and_partial_updates(self):
        self.bridge.control({"mode": "bar", "latency": 0})
        self.bridge.control({"mode": "beat"})
        self.assertEqual(self.commands, [
            ("/set-carabiner", "beat-align", 1), ("/set-carabiner", "latency", 0),
            ("/set-carabiner", "beat-align", 0)])
        self.assertEqual(self.bridge.snapshot()["sent"], {"latency": 0, "mode": "beat"})
        self.bridge.alignment = "guide"
        self.bridge.control({"mode": "beat"})
        self.assertEqual(self.commands[-1], ("/set-carabiner", "beat-align", 1))

    def test_no_partial_or_unsafe_sends(self):
        for invalid in [None, [], {}, {"mode": "test"}, {"mode": "bar", "latency": -1},
                        {"latency": 501}, {"latency": 1.5}, {"latency": True},
                        {"player": 1, "sync": 1}, {"player": True, "sync": True},
                        {"player": 3, "sync": False}, {"mode": "bar", "master": 1}]:
            with self.assertRaises(ValueError):
                self.bridge.control(invalid)
        self.assertEqual(self.commands, [])

    def test_no_sync_request_to_reserved_number_or_unknown_state(self):
        for n in (2, 4):
            self.bridge.receive("/device/found", [n, "CDJ-3000", "169.254.1.4"])
            if n == 4:
                self.bridge.receive("/sync/4", [1])
            with self.assertRaises(ValueError):
                self.bridge.control({"player": n, "sync": False})
        self.assertFalse(self.commands)

    def test_sync_waits_for_observed_state(self):
        self.bridge.control({"player": 1, "sync": False})
        self.assertTrue(self.bridge.snapshot()["players"][0]["sync"])
        self.bridge.receive("/sync/1", [0])
        self.assertFalse(self.bridge.snapshot()["players"][0]["sync"])
        self.bridge.control({"player": 1, "sync": True})
        self.assertEqual(self.commands, [("/set-sync", -1), ("/set-sync", 1)])

    def test_master_is_reported_by_the_bridge_not_inferred_from_osc_or_commands(self):
        self.bridge.receive("/pi/master", [1, 4, 4, "held", 0])
        self.bridge.receive("/master/none", [])
        self.assertEqual(self.bridge.snapshot()["master"], 4)
        self.bridge.control({"master_lock": False})
        self.assertTrue(self.bridge.snapshot()["master_lock"]["enabled"])
        self.bridge.receive("/pi/master", [0, 4, 1, "free", 0])
        self.bridge.control({"reclaim": True})
        self.assertEqual(self.bridge.snapshot()["master"], 1)
        self.bridge.receive("/pi/master", [0, 4, 4, "held", 1])
        self.assertEqual(self.bridge.snapshot()["master"], 4)
        self.bridge.control({"master_lock": True})
        self.assertEqual(self.commands, [("/pi/master", c) for c in ("unlock", "reclaim", "lock")])
        self.assertEqual(self.bridge.snapshot()["sent"], {})

    def test_reclaim_only_when_ready_and_not_in_flight(self):
        for phase in ("waiting", "queued", "settling", "requesting", "held"):
            self.bridge.receive("/pi/master", [1, 4, 4 if phase == "held" else 1, phase, 0])
            with self.assertRaises(ConnectionError):
                self.bridge.control({"reclaim": True})
        self.bridge.receive("/pi/master", [1, 4, 1, "failed", 3])
        self.bridge.link["peers"] = 0
        with self.assertRaises(ConnectionError):
            self.bridge.control({"reclaim": True})
        self.bridge.link["peers"] = 1
        self.bridge.control({"reclaim": True})
        self.assertEqual(self.commands, [("/pi/master", "reclaim")])

    def test_old_bridge_bad_packets_and_stale_lock_are_read_only(self):
        for args in ([1, 4, 1, "free"], [1, 4, 1, "oops", 0], [1, 4, 1, "held", 4],
                     [0, "4", 1, "free", 0], [0, 4, 1.0, "free", 0], [2, 4, 1, "free", 0]):
            self.bridge.receive("/pi/master", args)
        with self.assertRaises(ConnectionError):
            self.bridge.control({"master_lock": False})
        self.bridge.receive("/pi/master", [1, 4, 4, "held", 0])
        for data in ({"master_lock": 1}, {"reclaim": 1}, {"reclaim": False},
                     {"master_lock": False, "reclaim": True}, {"mode": "bar", "reclaim": True}):
            with self.assertRaises(ValueError):
                self.bridge.control(data)
        self.now += 3
        self.bridge.receive("/master/player", [1])
        self.assertEqual(self.bridge.snapshot()["master"], 1)
        self.assertIsNone(self.bridge.snapshot()["master_lock"])
        with self.assertRaises(ConnectionError):
            self.bridge.control({"reclaim": True})
        self.assertFalse(self.commands)

    def test_no_spurious_beats_or_stale_devices(self):
        self.bridge.receive("/master/none", [])
        self.bridge.receive("/device/found", [33, "DJM-900", "169.254.1.33"])
        self.bridge.receive("/beat", [1, 3, 125.75, 120.0, 1.0])
        self.bridge.receive("/beat", [33, 1, 90.0, 90.0, 1.0])
        self.assertEqual(self.bridge.snapshot()["players"], [
            dict(id=1, name="DJS-1000", bpm=125.75, sync=True, beat=3)])
        self.now = 2
        self.assertIsNone(self.bridge.snapshot()["players"][0]["beat"])
        self.now = STALE + 1
        self.bridge.receive("/master/none", [])
        self.assertEqual(self.bridge.snapshot()["players"], [])
        self.assertIsNone(self.bridge.snapshot()["link"])
        with self.assertRaises(ConnectionError):
            self.bridge.control({"mode": "bar"})

    def test_lost_device_and_connection(self):
        self.bridge.receive("/device/lost", [1, "DJS-1000", "169.254.1.1"])
        self.assertEqual(self.bridge.snapshot()["players"], [])
        self.bridge.control({"mode": "bar"})
        self.now += STALE
        self.assertFalse(self.bridge.snapshot()["obc"])
        self.assertEqual(self.bridge.sent, {})
        with self.assertRaises(ConnectionError):
            self.bridge.control({"latency": 10})

    def test_ignore_untrusted_and_malformed_traffic(self):
        b = Bridge()
        b.datagram_received(osc.message("/master/none"), ("10.0.0.1", 1))
        b.datagram_received(b"/master", (LOCAL, 1))
        self.assertFalse(b.online())
        b.receive("/error", ["unknown port"])
        self.assertEqual(b.snapshot()["error"], "unknown port")
        self.assertFalse(self.commands)


class KeyTests(unittest.TestCase):
    def test_permissions_and_reuse(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "panel" / "key"
            key = panel.get_key(path)
            self.assertEqual(path.stat().st_mode & 0o777, 0o600)
            self.assertEqual(panel.get_key(path), key)
            path.chmod(0o644)
            with self.assertRaises(ValueError):
                panel.get_key(path)


class NetworkTests(unittest.IsolatedAsyncioTestCase):
    """Real HTTP, TCP and UDP sockets on loopback with two simulated daemons."""
    async def asyncSetUp(self):
        class FakeOBC(asyncio.DatagramProtocol):
            def __init__(self):
                self.control = asyncio.Queue()

            def connection_made(self, transport):
                self.transport = transport

            def datagram_received(self, data, sender):
                path, args = osc.decode(data)
                address = (sender[0], sender[1] + 1)
                if path == "/master" and args != ["stop"]:
                    for msg in [("/master/none",), ("/device/found", 1, "DJS-1000", "169.254.1.1"),
                                ("/sync/1", 1)]:
                        self.transport.sendto(osc.message(*msg), address)
                if path == "/pi/master" and args == ["status"]:
                    self.transport.sendto(osc.message(path, 0, 4, 1, "free", 0), address)
                elif path.startswith("/set-") or path == "/pi/master":
                    self.control.put_nowait((path, args))

        async def fake_link(reader, writer):
            try:
                for bpm in (125, 128):
                    writer.write(f"status {{ :peers 2 :bpm {bpm}.000 }}\n".encode())
                await writer.drain()
                await reader.read()
            finally:
                writer.close()
                await writer.wait_closed()

        loop = asyncio.get_running_loop()
        transport, self.obc = await loop.create_datagram_endpoint(FakeOBC, local_addr=(LOCAL, 0))
        self.addCleanup(transport.close)
        link = await asyncio.start_server(fake_link, LOCAL, 0)
        self.addAsyncCleanup(link.wait_closed)
        self.addCleanup(link.close)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind((LOCAL, 0))
            source = probe.getsockname()[1]
        bridge = Bridge(transport.get_extra_info("sockname")[1], source,
                        link.sockets[0].getsockname()[1])
        self.client = TestClient(TestServer(panel.create_app(bridge, "fake-key-for-test")))
        self.addAsyncCleanup(self.client.close)
        await self.client.start_server()
        self.headers = {"Authorization": "Bearer fake-key-for-test"}
        for _ in range(50):
            if bridge.players and bridge.master_lock and bridge.link and bridge.link["bpm"] == 128:
                break
            await asyncio.sleep(.01)

    async def test_only_assets_public(self):
        for path in ["/", "/panel.js", "/panel.css"]:
            response = await self.client.get(path)
            self.assertEqual(response.status, 200)
            self.assertNotIn("fake-key-for-test", await response.text())
        for path in ["/panel.py", "/key", "/.git/config"]:
            self.assertEqual((await self.client.get(path)).status, 404)
        self.assertEqual((await self.client.get("/api/status")).status, 401)
        self.assertEqual((await self.client.post("/api/control", json={"latency": 0})).status, 401)
        self.assertEqual((await self.client.post("/api/control", json={"reclaim": True})).status, 401)
        self.assertTrue(self.obc.control.empty())

    async def test_end_to_end(self):
        data = await (await self.client.get("/api/status", headers=self.headers)).json()
        self.assertEqual(data["link"], {"peers": 2, "bpm": 128})
        self.assertEqual(data["players"][0]["name"], "DJS-1000")
        self.assertEqual(data["master_lock"], dict(enabled=False, owner=1, pi=4, phase="free", attempts=0))
        self.assertEqual(data["sent"], {})
        self.assertTrue(self.obc.control.empty())
        for request, expected in [({"mode": "bar"}, ("/set-carabiner", ["beat-align", 1])),
                                  ({"latency": 15}, ("/set-carabiner", ["latency", 15])),
                                  ({"player": 1, "sync": False}, ("/set-sync", [-1])),
                                  ({"master_lock": True}, ("/pi/master", ["lock"])),
                                  ({"master_lock": False}, ("/pi/master", ["unlock"])),
                                  ({"reclaim": True}, ("/pi/master", ["reclaim"]))]:
            response = await self.client.post("/api/control", headers=self.headers, json=request)
            self.assertEqual(response.status, 202)
            self.assertEqual(await asyncio.wait_for(self.obc.control.get(), 1), expected)

    async def test_invalid_requests(self):
        for kwargs, status in [({"json": {"command": "/master"}}, 400), ({"data": "{}"}, 415),
                               ({"json": {"mode": "bar", "latency": -1}}, 400),
                               ({"json": {"mode": "a" * 1500}}, 413)]:
            response = await self.client.post("/api/control", headers=self.headers, **kwargs)
            self.assertEqual(response.status, status)
        self.assertTrue(self.obc.control.empty())
