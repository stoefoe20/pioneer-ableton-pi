# Pioneer Ableton Pi

Headless bridge from Ableton Link to Pioneer Pro DJ Link on a Raspberry Pi 4.
This project packages the existing [Open Beat Control](https://github.com/Deep-Symmetry/open-beat-control)
program from Deep Symmetry; it does not rewrite Beat Link Trigger.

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
systemd service, and enables it at boot. It is safe to run again to reinstall
the same release and service settings.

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

Open Beat Control is licensed under EPL-2.0. Its included Carabiner component
is licensed under GPL-2.0. This repository downloads the upstream JAR rather
than redistributing it; see the upstream repositories for license texts.
