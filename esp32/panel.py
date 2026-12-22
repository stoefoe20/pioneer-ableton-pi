"""Adapt the existing browser client to the firmware at build time."""
from pathlib import Path
import gzip
import re
import sys

web = Path(__file__).resolve().parents[1] / "link-panel" / "web"
page = (web / "index.html").read_text()
js = (web / "panel.js").read_text()
css = (web / "panel.css").read_text()
page = re.sub(r"<details>.*?</details>",
              "<details><summary>Waar vind ik de code?</summary><p>Open de seriële monitor op 115200 baud. Gebruik de code achter Code.</p></details>", page)
page = (page.replace("Raspberry Pi", "ESP32 · Link Bridge")
        .replace("Wachten op spelers. Controleer de netwerkkabels en Open Beat Control.",
                 "Wachten op de DJS-1000 als speler 1.")
        .replace("Open Beat Control", "Ethernet")
        .replace("Carabiner", "Ableton Link")
        .replace("OBC bevestigt deze instellingen niet. Controleer de uitlijning op gehoor.",
                 "Instellingen gelden tot de volgende herstart.")
        .replace("standaard van OBC", "standaard")
        .replace("Laatst verzonden", "Instellingen")
        .replace("Pi", "ESP32")
        .replace('<div class="connections panel">', '''<div class="connections panel">
          <div><span>DJ-netwerk</span><span id="ip">—</span></div>
          <div><span>Link-berichten</span><span id="linkTraffic">—</span></div>
          <div><span>Beats verzonden</span><span id="tx">—</span></div>
          <div><span>Vrij geheugen</span><span id="heap">—</span></div>'''))
js = (js.replace("Geen OSC-antwoord. Controleer beat-link-pi.service op de Pi.", "Wachten op ethernet.")
      .replace("OBC meldt een fout. ", "")
      .replace("Verzonden naar Open Beat Control.", "Verzonden naar de ESP32.")
      .replace("Carabiner is niet bereikbaar.", "De Link-klok is nog niet gestart.")
      .replace("Geen masterstatus. Controleer of de bridge is bijgewerkt en met --ableton-master draait.",
               "Wachten op de status van de DJS-1000.")
      .replace("Pi", "ESP32")
      .replace('lamp("carabiner", !!link, link ? "Online" : "Geen antwoord");',
               'lamp("carabiner", !!link?.peers, link?.peers ? "Verbonden" : "Geen peers");')
      .replace('link ? link.bpm.toFixed(2)', 'link?.peers ? link.bpm.toFixed(2)')
      .replace('renderPlayers(players, data.master);', '''renderPlayers(players, data.master);
  $("ip").textContent = data.ip || "—";
  $("linkTraffic").textContent = data.ip ? data.linkRx + " in · " + data.linkTx + " uit" : "—";
  $("tx").textContent = data.tx;
  $("heap").textContent = Math.floor(data.heap / 1024) + " KiB";''')
      .replace('renderPlayers([], null);', '''renderPlayers([], null);
    $("ip").textContent = $("linkTraffic").textContent = $("tx").textContent = $("heap").textContent = "—";'''))
assert 'data.heap' in js and 'id="heap"' in page and 'Open Beat Control' not in page
assert set(re.findall(r'\$\("(\w+)"\)', js)) <= set(re.findall(r'id="(\w+)"', page))
output = Path(sys.argv[1])
with output.open("w") as out:
    for name, body in [("html", page), ("style", css), ("script", js)]:
        data = gzip.compress(body.encode(), mtime=0)
        out.write("static const unsigned char " + name + "[] = {\n")
        for i in range(0, len(data), 24):
            out.write(",".join(str(x) for x in data[i:i+24]) + ",\n")
        out.write("};\n")
