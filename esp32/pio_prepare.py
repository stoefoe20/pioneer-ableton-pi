"""PlatformIO uses SCons for compilation, so it skips the Ninja asset rule."""
from pathlib import Path
import subprocess
import sys

from SCons.Script import GetOption, Import

Import("env")

if not GetOption("clean"):
    root = Path(env.subst("$PROJECT_DIR"))
    build = Path(env.subst("$BUILD_DIR"))
    subprocess.run([sys.executable, str(root / "prepare.py")], check=True)
    if not (root.parent / "link-panel/web/index.html").is_file():
        raise SystemExit("Open esp32/ inside the full repository. The folder link-panel/web is required.")
    build.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(root / "panel.py"), str(build / "assets.inc")], check=True)
