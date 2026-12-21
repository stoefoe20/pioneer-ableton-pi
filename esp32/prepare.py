"""Install and check the same Ableton Link headers for ESP-IDF and PlatformIO."""
from pathlib import Path
import subprocess
import tempfile

LINK = Path(__file__).resolve().parent / "vendor" / "link"
REVISION = "45931b8bd2a7066f1950f2a0beab81a0c51f28fe"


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
    except FileNotFoundError as ex:
        raise SystemExit("Install Git, add it to PATH and restart VS Code.") from ex
