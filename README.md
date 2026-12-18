# Pioneer Ableton Pi

Headless bridge from Ableton Link to Pioneer Pro DJ Link on a Raspberry Pi 4.
This project uses the existing [Open Beat Control](https://github.com/Deep-Symmetry/open-beat-control)
program from Deep Symmetry. The modified v0.1.1 entry point handles an
asynchronous beat-sender startup and optionally skips background track analysis.

The included systemd service starts at boot with **Full Sync** and Ableton Link
as the tempo source. The Pi appears on Pro DJ Link as virtual player **4** and
relays the Ableton tempo to Pioneer players that are set to Sync. The DJS-1000
can use player 1, leaving 2 and 3 free for later.

## Optional Wi-Fi panel

Already running this bridge? Install **only** the [Dutch phone panel](link-panel/README.md)
from this checkout. Connect the Pi and phone to a dedicated private Wi-Fi network first.
The separate service leaves the running bridge and its network settings alone.

```sh
sudo ./link-panel/install.sh
sudo cat /var/lib/link-panel/key
```

Open the URL printed by the installer and enter the code. To try the controls
offline first, open [web/index.html](link-panel/web/index.html) from a local
checkout in your browser. The demo never contacts the Pi.

The guide includes a wiring plan for two SC6000M PRIME players, an X1850 PRIME,
a DJS-1000 and the Pi, a downbeat test, and the optional `--sync-only` mode.

## Requirements

- Raspberry Pi 4 with Raspberry Pi OS **32-bit** (`armhf`).
- Network connection to the same Pro DJ Link network as the DJS-1000.
- Pioneer player number 4 must be free.
- Ableton Live (or another Ableton Link participant) on a network that permits
  Ableton Link discovery.

The bundled Carabiner binary supports Raspberry Pi Linux 32-bit, not the
standard 64-bit ARM build. The installer checks the OS architecture and exits
if it is not `armhf`. Open Beat Control 0.1.1 is an older upstream release.
Recheck timing on your hardware after any change.

## Install on the Pi

For a new bridge installation, clone the repository and run the main installer.
If the repository is private, use your authenticated GitHub remote instead.

```sh
git clone https://github.com/stoefoe20/pioneer-ableton-pi.git
cd pioneer-ableton-pi
sudo ./install.sh
```

The installer installs Java and download tools, downloads the official
Open Beat Control v0.1.1 release, verifies its SHA-256 checksum, installs the
patched entry point and systemd service, enables it at boot, and restarts it.
It is safe to run again to reinstall the same release and service settings.
Restarting interrupts synchronization, so do not update during a performance.

To update an existing installation, run from the cloned repository:

```sh
git pull
sudo ./install.sh
```

If Git is not installed yet:

```sh
sudo apt update
sudo apt install -y git
```

## Verify and operate

1. Enable Ableton Link in Ableton Live.
2. Connect the Pi and DJS-1000 to the Pro DJ Link network.
3. Set the DJS-1000 to Sync.
4. Check the service and logs:

   ```sh
   systemctl status beat-link-pi.service
   sudo journalctl -u beat-link-pi.service -b -f
   ```

5. Change tempo in Ableton and verify that the DJS-1000 follows.

If player 4 is occupied, the Pi cannot come online with the configured number;
the service will not silently choose another player. Reassign the conflicting
device before starting the bridge.

### Beat and bar alignment

The bridge uses bar alignment by default; `--beat-align` is intentionally
absent because it selects beat-only alignment. Bar alignment attempts to
align the virtual player with the Link timeline, but a physical player may
only follow individual beats rather than the first beat of the bar.

The v0.1.1 bridge could request master status from another player and check
the result before the asynchronous handoff completed. In that case it might
never start its virtual player's beat sender. The patched entry point starts
the virtual player in Full Sync even while the handoff is pending, and
re-establishes the bridge when the virtual player comes back online. Check the
first beat of the bar as well as tempo after a handoff.

When diagnosing missing beats, check the Pi's logs and use a packet capture on
the Pioneer interface to see whether the Pi sends UDP packets on port 50001.
A running service or matching BPM alone does not confirm beat packets are
being sent. A capture can contain IP addresses; redact them before sharing.

### Master button behavior

The service starts Open Beat Control with `--bridge --ableton-master`, which
selects Carabiner Full Sync (`:full`) and makes the Pi's virtual player the
Pro DJ Link tempo master so that it can relay the Ableton Link tempo. Full Sync
is bidirectional, not a lock: pressing Master on a Pioneer device can hand
Pro DJ Link master status to that device, after which the bridge may follow it.
The panel does not force the master role. In a rehearsal, restart the bridge
to request it again if needed. This interrupts sync. Drum Machine mode on a
DJS-1000 with compatible firmware prevents it from taking the master role.

### Service commands

```sh
sudo systemctl restart beat-link-pi.service
sudo journalctl -u beat-link-pi.service -b -f
sudo systemctl disable --now beat-link-pi.service
```

## Network and safety notes

- Keep the Pi on the same local network as the Pioneer equipment and Ableton
  Link peers. Multicast discovery can fail across VLANs, guest networks, or
  Wi-Fi client isolation.
- Open Beat Control also listens for OSC on UDP port 17002. Do not expose it
  to untrusted networks.
- Test the setup outside a live performance first. Pro DJ Link behavior is
  unofficial and may depend on device models and firmware.

## Upstream and licensing

- [Open Beat Control](https://github.com/Deep-Symmetry/open-beat-control),
  release [v0.1.1](https://github.com/Deep-Symmetry/open-beat-control/releases/tag/v0.1.1)
- [Beat Link Trigger Ableton Link guide](https://github.com/Deep-Symmetry/beat-link-trigger/blob/main/doc/modules/ROOT/pages/Link.adoc)

Open Beat Control is licensed under EPL-2.0; the modified upstream entry point
and its license are in `src/open_beat_control/`. The JAR's included Carabiner
component is licensed under GPL-2.0. This repository downloads the upstream JAR
rather than redistributing it; see upstream for its license texts.
