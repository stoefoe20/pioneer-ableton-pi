"""Run the actual gzip-compressed ESP32 assets in Chrome with simulated API data."""
import gzip
from html import escape
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
chrome = shutil.which("google-chrome") or shutil.which("chromium")
with tempfile.TemporaryDirectory() as tmp:
    assets = Path(tmp) / "assets.inc"
    subprocess.run([sys.executable, "-X", "utf8=0", root / "panel.py", assets],
                   check=True, env={"LC_ALL": "C", "PYTHONCOERCECLOCALE": "0"})
    bodies = {}
    for name, body in re.findall(r"char (\w+)\[\] = \{\n(.*?)\};", assets.read_text(), re.S):
        data = bytes(map(int, body.strip().rstrip(",").split(",")))
        bodies[name] = gzip.decompress(data).decode("utf-8")
    assert "−10" in bodies["html"] and "·" in bodies["script"]
    page = Path(tmp) / "index.html"
    checks = (root / "test" / "panel-check.js").read_text(encoding="utf-8")
    panel = bodies["html"].replace('<link rel="stylesheet" href="panel.css">',
                                   '<style>' + bodies['style'] + '</style>')
    panel = panel.replace('<script defer src="panel.js"></script>', '')
    panel = panel.replace('</body>', '<script>' + bodies['script'] + '\n' + checks + '</script></body>')
    for width in (320, 390, 1080):
        # A fixed iframe also exercises widths below the browser's window minimum.
        page.write_text(f'<meta charset="utf-8"><iframe width="{width}" height="1600" '
                        f'srcdoc="{escape(panel)}"></iframe>', encoding="utf-8")
        result = subprocess.run([chrome, "--headless", "--disable-gpu",
                                 "--user-data-dir=" + tmp + "/profile",
                                 "--virtual-time-budget=1000", "--dump-dom", page.as_uri()],
                                check=True, capture_output=True, timeout=20)
        document = result.stdout.decode("utf-8")
        assert 'data-test="passed"' in document, document[-800:] + result.stderr.decode()[-500:]
        print("PASS panel", width)
