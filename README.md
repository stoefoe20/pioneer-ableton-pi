# Pioneer Ableton Pi

Headless bridge from Ableton Link to Pioneer Pro DJ Link on a Raspberry Pi 4.
This project uses the existing [Open Beat Control](https://github.com/Deep-Symmetry/open-beat-control)
program from Deep Symmetry; it does not rewrite Beat Link Trigger. It includes
one modified entry-point file from the v0.1.1 release to fix a possible
beat-sender startup issue.

The included systemd service starts at boot with **Full Sync** and Ableton Link
as the tempo source. The Pi appears on Pro DJ Link as virtual player **4** and
relays the Ableton tempo to Pioneer players that are set to Sync. The DJS-1000
can use player 1, leaving 2 and 3 free for later.

## Requirements

- Raspberry Pi 4 with Raspberry Pi OS **32-bit** (`armhf`).
- Network connection to the same Pro DJ Link network as the DJS-1000.
- Pioneer player number 4 must be free.
- Ableton Live (or another Ableton Link participant) on a network that permits
  Ableton Link discovery.

The bundled Carabiner binary supports Raspberry Pi Linux 32-bit, not the
standard 64-bit ARM build. The installer checks the OS architecture and exits
if it is not `armhf`. Open Beat Control 0.1.1 is an older upstream release and
has not been tested by this project on a Pi 4 or DJS-1000.

## Install on the Pi

This repository is private. First configure GitHub access on the Pi (for
example, add its SSH public key to your GitHub account), then clone and run:

```sh
git clone git@github.com:stoefoe20/pioneer-ableton-pi.git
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

Git must be configured to use the same SSH key used to clone the private
repository. If needed, use `GIT_SSH_COMMAND` with that key for `git pull`.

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
re-establishes the bridge when the virtual player comes back online. These
changes have not yet been verified on the user's Pi and DJS-1000.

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
To return control to Ableton, appoint virtual player 4 as master again. The
physical Master button does not necessarily do that automatically.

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
