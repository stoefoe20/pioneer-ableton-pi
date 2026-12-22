"""Build the ESP32 panel using the Pi layout and styles, with a one-way controller."""
from pathlib import Path
import gzip
import re
import sys

root = Path(__file__).resolve().parent
web = root.parent / "link-panel" / "web"
page = (web / "index.html").read_text(encoding="utf-8")
css = (web / "panel.css").read_text(encoding="utf-8")
js = (root / "panel.js").read_text(encoding="utf-8")


def section(start, end, replacement):
    """Fail the build if a required layout anchor has changed."""
    global page
    i = page.index(start)
    j = page.index(end, i) + len(end)
    page = page[:i] + replacement + page[j:]


section("<details>", "</details>", """<details><summary>Waar vind ik de code?</summary>
        <p>Open de seriële monitor op 115200 baud. Gebruik de code achter Code.</p></details>""")
section('<label for="source"', '</select>', '''<span class="eyebrow">Tel in de maat</span>
            <span class="muted">Ableton Link · 4/4</span>''')
section('<div id="decks">', '</section>', '''<article id="deck" hidden>
            <span class="deck-id">1</span>
            <div class="model"><strong>DJS-1000</strong><small id="feedback"></small></div>
            <div class="speed"><strong id="deckBpm">—</strong> <small>BPM</small></div>
            <span class="sync" id="sync">Sync —</span>
          </article>
          <p id="empty" class="muted">Wachten op de DJS-1000 als speler 1.</p>
          <div class="master">
            <div class="headline"><span class="eyebrow">Tempo master</span><strong id="owner">—</strong></div>
            <div class="headline"><span>Beatuitvoer</span><span class="lamp" id="output">—</span></div>
            <div class="headline"><span>Beats verzonden</span><strong id="tx">—</strong></div>
            <p class="hint" id="masterInfo" role="status"></p>
            <button class="sync" id="retry" hidden>Opnieuw proberen</button>
            <p class="hint" id="masterError" role="alert" hidden></p>
          </div>
        </section>''')
section('<fieldset>', '</fieldset>', '''<fieldset>
              <legend class="eyebrow">Beat en maat</legend>
              <p class="hint">De ESP32 volgt Ableton Link en stuurt de DJS-1000 aan. De masterrol is vergrendeld.</p>
            </fieldset>''')
section('<div class="connections panel">', '</div>\n      </div>\n      <footer>', '''<div class="connections panel">
          <div><span>Ethernet</span><span id="ethernet" class="lamp">—</span></div>
          <div><span>DJ-netwerk</span><span id="ip">—</span></div>
          <div><span>Ableton Link</span><span id="link" class="lamp">—</span></div>
          <div><span>Link-berichten</span><span id="linkTraffic">—</span></div>
          <div><span>Statusberichten DJS</span><span id="statusRx">—</span></div>
          <div><span>Beats van DJS</span><span id="beatRx">—</span></div>
          <div><span>Vrij geheugen</span><span id="heap">—</span></div>
        </div>
      </div>
      <footer>''')
section('<template id="row">', '</template>', '')
section('<span class="tag" id="demoTag"', '</span>', '')
section('<button class="text-btn" id="demoReset"', '</button>', '')
page = (page.replace("Raspberry Pi", "ESP32 · Link Bridge")
        .replace("van de Pi", "van de ESP32")
        .replace("OBC bevestigt deze instellingen niet. Controleer de uitlijning op gehoor.",
                 "Instellingen gelden tot de volgende herstart.")
        .replace("standaard van OBC", "standaard")
        .replace("Laatst verzonden", "Instellingen"))
css += """
.master .headline { margin-bottom: 12px }
#sync { text-align: center; border-radius: 9px; background: #303238 }
#sync.on { color: var(--accent); background: #263221 }
#retry { width: 100%; margin-top: 12px }
.connections > div span:last-child { overflow-wrap: anywhere; text-align: right }
@media (max-width: 390px) {
  #deck { grid-template-columns: 31px minmax(0,1fr) auto; gap: 7px }
  .speed { grid-column: 2; grid-row: 2 }
  #sync, .deck-id { grid-row: 1 / 3 }
  #sync { grid-column: 3; min-width: 70px }
  .beat-head .muted { font-size: 12px }
}
"""
assert not re.search(r'\bPi\b|OBC|Carabiner|Open Beat Control', page)
assert set(re.findall(r'\$\("(\w+)"\)', js)) <= set(re.findall(r'id="(\w+)"', page))
with Path(sys.argv[1]).open("w", encoding="ascii") as out:
    for name, body in [("html", page), ("style", css), ("script", js)]:
        data = gzip.compress(body.encode("utf-8"), mtime=0)
        out.write("static const unsigned char " + name + "[] = {\n")
        for i in range(0, len(data), 24):
            out.write(",".join(str(x) for x in data[i:i+24]) + ",\n")
        out.write("};\n")
