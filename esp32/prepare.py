"""Install and check the same Ableton Link headers for ESP-IDF and PlatformIO."""
from pathlib import Path
import subprocess
import tempfile

LINK = Path(__file__).resolve().parent / "vendor" / "link"
REVISION = "45931b8bd2a7066f1950f2a0beab81a0c51f28fe"


def discovery_header(source):
    """Adapt only the pinned Link 3.1.5 messenger. Keep the checkout pristine."""
    start = source.index("        // On Linux multicast messages")
    end = source.index("        if (!ignoreIpV4Message)", start)
    if "to_v4(), 24);" not in source[start:end]:
        raise ValueError("Unexpected Ableton Link IPv4 filter")
    source = source[:start] + """        // Link Bridge: use the actual DJ interface and IPv4 netmask.
        const auto local = mInterface->endpoint().address();
        const bool ignoreIpV4Message =
          !local.is_v4() || !from.address().is_v4() ||
          header.messageType < v1::kAlive || header.messageType > v1::kByeBye ||
          !::bridge_link::accept(local.to_v4().to_uint(), from.address().to_v4().to_uint());
""" + source[end:]
    for anchor, extra in [
        ("#pragma once", '#define BRIDGE_LINK_DISCOVERY 1\n#include <LinkDiscovery.hpp>'),
        ("    iface.send(buffer.data(), numBytes, to);", "    ++::bridge_link::tx;"),
        ("  catch (const std::runtime_error& err)\n  {", "    ++::bridge_link::sendErrors;"),
    ]:
        if source.count(anchor) != 1:
            raise ValueError(f"Unexpected Link header at {anchor}")
        source = source.replace(anchor, anchor + "\n" + extra)
    return source


def prepare_discovery():
    header = Path("ableton/discovery/UdpMessenger.hpp")
    output = LINK.parent / "bridge" / header
    content = discovery_header((LINK / "include" / header).read_text(encoding="utf-8"))
    if not output.exists() or output.read_text(encoding="utf-8") != content:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(content, encoding="utf-8")


def verify(path):
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=path, text=True)
    if head.strip() != REVISION or not (path / "include/ableton/Link.hpp").is_file():
        raise SystemExit("Unexpected Ableton Link version in vendor/link")
    subprocess.run(["git", "diff", "--quiet", "HEAD", "--", "include"], cwd=path, check=True)


def prepare():
    if LINK.exists():
        verify(LINK)
        return
    LINK.parent.mkdir(exist_ok=True)
    # Interrupted downloads must not leave a partial checkout in vendor/link.
    with tempfile.TemporaryDirectory(dir=LINK.parent) as tmp:
        checkout = Path(tmp) / "link"
        subprocess.run(["git", "clone", "--depth", "1", "--branch", "Link-3.1.5",
                        "https://github.com/Ableton/link.git", str(checkout)], check=True)
        verify(checkout)
        checkout.rename(LINK)


if __name__ == "__main__":
    try:
        prepare()
        prepare_discovery()
    except FileNotFoundError as ex:
        raise SystemExit("Install Git, add it to PATH and restart VS Code.") from ex
