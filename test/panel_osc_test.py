"""Verify the panel's wire format and real OBC response path on a CI runner."""
import socket
import subprocess
import sys
import time

from bridge import Bridge, LOCAL
import osc


def wait_for(enabled, owner, phase):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError("OSC fixture stopped unexpectedly")
        bridge.send("/pi/master", "status")
        try:
            bridge.datagram_received(*rx.recvfrom(4096))
        except socket.timeout:
            continue
        m = bridge.snapshot()["master_lock"]
        if m and (m["enabled"], m["owner"], m["phase"]) == (enabled, owner, phase):
            print("Confirmed", m)
            return
        time.sleep(.05)
    raise AssertionError((enabled, owner, phase, bridge.snapshot()))


with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx, socket.socket(
        socket.AF_INET, socket.SOCK_DGRAM) as rx:
    bridge = Bridge()
    tx.bind((LOCAL, bridge.source))
    rx.bind((LOCAL, bridge.source + 1))
    rx.settimeout(.25)
    bridge.send = lambda *args: tx.sendto(osc.message(*args), bridge.target)
    with subprocess.Popen(["java", "-Djava.awt.headless=true", "-cp", sys.argv[1],
                           "clojure.main", "test/osc_fixture.clj"], stdin=subprocess.PIPE) as process:
        try:
            wait_for(False, 1, "free")
            bridge.control({"master_lock": True})
            wait_for(True, 4, "held")
            bridge.control({"master_lock": False})
            wait_for(False, 4, "held")
            process.stdin.write(b"MASTER\n")
            process.stdin.flush()
            wait_for(False, 1, "free")
            bridge.link, bridge.last_link = {"bpm": 120, "peers": 2}, bridge.clock()
            bridge.control({"reclaim": True})
            wait_for(False, 4, "held")
        finally:
            process.terminate()
