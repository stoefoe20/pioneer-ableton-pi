from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from network import configure
import panel


class NetworkTests(unittest.TestCase):
    def test_hotspot_waits_for_expected_address(self):
        with patch("panel.time.sleep") as sleep, patch(
            "panel.interface_ip", side_effect=[OSError(), "10.0.0.4", "192.168.77.1"]
        ):
            self.assertEqual(panel.wifi_address("wlan0", "192.168.77.1"), "192.168.77.1")
            self.assertEqual(sleep.call_count, 2)

    def test_cable_and_address_states(self):
        with patch("panel.Path.read_text", side_effect=["0", "1", "1", "1", FileNotFoundError()]), \
             patch("panel.interface_ip", side_effect=[OSError(), "169.254.2.3", "10.0.0.3"]):
            self.assertEqual(panel.ethernet_status()["state"], "no-carrier")
            self.assertEqual(panel.ethernet_status()["state"], "waiting")
            self.assertEqual(panel.ethernet_status(), {"state": "link-local", "ip": "169.254.2.3"})
            self.assertEqual(panel.ethernet_status(), {"state": "addressed", "ip": "10.0.0.3"})
            self.assertEqual(panel.ethernet_status()["state"], "missing")

    def test_refuse_overlapping_dj_subnet(self):
        info = [{"local": "192.168.10.2", "prefixlen": 16}]
        configure.check_overlap([{"ifname": "wlan0", "addr_info": info}])
        with self.assertRaises(ValueError):
            configure.check_overlap([{"ifname": "eth0", "addr_info": info}])

    def test_secret_permissions_and_reuse(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "wifi-password"
            first = configure.read_password(path, False)
            self.assertGreaterEqual(len(first), 16)
            configure.save(path, first + "\n")
            self.assertEqual(path.stat().st_mode & 0o777, 0o600)
            self.assertEqual(configure.read_password(path, False), first)
            configure.save(path, "password\n[ipv4]\nmethod=shared")
            with self.assertRaises(ValueError):
                configure.read_password(path, False)

    def test_password_change_requires_confirmation(self):
        with patch("sys.stdin.isatty", return_value=True), \
             patch("getpass.getpass", side_effect=["my-new-secret", "different"]):
            with self.assertRaises(ValueError):
                configure.read_password(None, True)

    def test_profile_selection_and_no_secret_in_arguments(self):
        placeholder = f"uuid={configure.AP_UUID}\npsk=LinkBridgePlaceholder\n"
        for version, mode in [((1, 42), "enabled"), ((1, 52), "fallback")]:
            with patch("network.configure.subprocess.check_output",
                       side_effect=[placeholder, "eth0"]) as nmcli:
                wifi, _ = configure.profiles(version, "test-password")
                self.assertIn("psk=test-password\n", wifi)
                self.assertNotIn("test-password", str(nmcli.call_args_list))
                first, second = [call.args[0] for call in nmcli.call_args_list]
                self.assertIn("--offline", first)
                self.assertIn("manual", first)
                self.assertNotIn("shared", first)
                self.assertEqual(second[second.index("ipv4.link-local") + 1], mode)
                self.assertEqual(second[second.index("ipv4.method") + 1], "auto")
        with self.assertRaises(ValueError):
            configure.profiles((1, 40), "test-password")
