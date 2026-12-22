"use strict";

const $ = id => document.getElementById(id);
const demo = location.protocol === "file:" || document.documentElement.hasAttribute("data-demo");
const labels = {bar: "Maat", beat: "Beat"};
const settings = $("settings");
const latency = $("latency");
let token = "";
let session = 0;
let state = null;
let sending = false;
let pending = {};
let selectedPlayer = "";
let mock;
let demoRequestAt;

function lamp(id, value, text) {
  $(id).textContent = text;
  $(id).className = "lamp" + (value == null ? "" : value ? " good" : " warning");
}

function note(message, warning = false) {
  $("result").textContent = message;
  $("result").classList.toggle("warning", warning);
}

function showLogin(message = "") {
  session++;
  token = "";
  state = null;
  pending = {};
  settings.reset();
  $("confirm").close();
  $("console").hidden = $("lock").hidden = true;
  $("login").hidden = false;
  $("loginError").textContent = message;
  $("key").value = "";
  lamp("connection", null, "Vergrendeld");
}

async function api(path, body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 3000);
  try {
    const headers = {Authorization: "Bearer " + token};
    if (body) headers["Content-Type"] = "application/json";
    const response = await fetch("/api/" + path, {
      method: body ? "POST" : "GET",
      body: body ? JSON.stringify(body) : undefined,
      signal: controller.signal,
      cache: "no-store",
      headers
    });
    const data = await response.json();
    if (!response.ok) {
      const error = new Error(data.error || "Onbekende fout op de Pi.");
      error.code = response.status;
      throw error;
    }
    return data;
  } finally {
    clearTimeout(timer);
  }
}

function updateDraft() {
  const mode = settings.elements.mode.value;
  $("help").textContent = mode === "beat" ? "Lijn de afzonderlijke tellen uit." :
    mode === "bar" ? "Lijn ook de eerste tel van elke vierkwartsmaat uit." :
    "Kies alleen wat je wilt wijzigen.";
  const dirty = Object.keys(pending).length > 0;
  $("reset").disabled = sending || !dirty;
  $("apply").disabled = sending || !state?.obc || !state.link || !dirty || !latency.validity.valid;
  $("apply").textContent = sending ? "Bezig…" : "Toepassen";
}

function selectMode(mode) {
  for (const input of settings.elements.mode) input.checked = input.value === mode;
}

function resetDraft() {
  pending = {};
  selectMode(state?.sent.mode);
  latency.value = state?.sent.latency ?? "";
  note("");
  updateDraft();
}

function edit(field, value) {
  if (value === null) delete pending[field];
  else pending[field] = value;
  note("");
  updateDraft();
}

settings.addEventListener("change", event => {
  if (event.target.name === "mode") edit("mode", event.target.value);
});
latency.addEventListener("input", () => {
  edit("latency", latency.value === "" ? null : latency.valueAsNumber);
});
for (const button of document.querySelectorAll("[data-step]")) {
  button.onclick = () => {
    const current = latency.value === "" ? 20 : latency.valueAsNumber;
    latency.value = Math.max(0, Math.min(500, Math.round(current) + Number(button.dataset.step)));
    edit("latency", latency.valueAsNumber);
  };
}
$("reset").onclick = resetDraft;

function renderBeats() {
  const deck = state?.players.find(item => String(item.id) === $("source").value);
  const beat = deck?.beat;
  Array.from($("beats").children).forEach((el, i) => el.classList.toggle("hit", i + 1 === beat));
  $("beats").ariaLabel = beat ? "Tel " + beat : "Geen beat ontvangen";
}

$("source").onchange = () => {
  selectedPlayer = $("source").value;
  renderBeats();
};

function renderPlayers(players, master) {
  const list = $("decks");
  const source = $("source");
  const ids = players.map(p => p.id).join(",");
  if (source.dataset.ids !== ids) {
    source.dataset.ids = ids;
    source.replaceChildren(...players.map(p => new Option("Speler " + p.id, p.id)));
    if (!players.length) source.add(new Option("Geen speler", ""));
    if (players.some(p => String(p.id) === selectedPlayer)) source.value = selectedPlayer;
    source.disabled = !players.length;
    list.replaceChildren(...players.map(() => $("row").content.cloneNode(true)));
  }
  $("count").textContent = players.length + (players.length === 1 ? " speler" : " spelers");
  $("empty").hidden = players.length !== 0;
  players.forEach((p, index) => {
    const row = list.children[index];
    const sync = row.querySelector("button");
    row.querySelector(".deck-id").textContent = p.id;
    row.querySelector(".model strong").textContent = p.name;
    row.querySelector(".model small").textContent = master === p.id ? "Tempo master" :
      p.id === 4 ? "Nummer 4 bezet!" : p.beat ? "Beat ontvangen" : "Geen recente beat";
    row.querySelector(".speed strong").textContent = p.bpm == null ? "—" : p.bpm.toFixed(2);
    sync.textContent = p.sync == null ? "Sync —" : p.sync ? "Sync aan" : "Sync uit";
    sync.classList.toggle("on", p.sync === true);
    sync.disabled = sending || !state.obc || p.sync == null || p.id > 3;
    sync.setAttribute("aria-label", "Speler " + p.id + " · " + sync.textContent);
    sync.onclick = () => askSync(p);
  });
  renderBeats();
}

function renderMaster() {
  const m = state?.master_lock;
  const owner = state?.master;
  const player = state?.players.find(p => p.id === owner);
  $("owner").textContent = !owner ? "Onbekend" : owner === m?.pi ? "Pi · Ableton Link" :
    player?.name || "Speler " + owner;
  $("masterLock").textContent = "Masterlock " + (!m ? "—" : m.enabled ? "aan" : "uit");
  $("masterLock").classList.toggle("on", !!m?.enabled);
  $("masterLock").setAttribute("aria-pressed", m ? String(m.enabled) : "mixed");
  $("masterLock").disabled = sending || !state?.obc || !m;
  $("reclaim").disabled = sending || !state?.obc || !state?.link?.peers ||
    !["free", "failed"].includes(m?.phase);
  $("simulate").hidden = !demo;
  $("simulate").disabled = m?.phase !== "held";
  const messages = {
    waiting: "Wachten op de bridge en minstens één andere Link-deelnemer.",
    held: m?.enabled ? "De Pi vraagt de rol automatisch terug bij een overname." :
      "De Pi is master. Andere spelers kunnen de rol overnemen.",
    free: "Automatisch terugvragen staat uit. Je kunt de Pi eenmalig master maken.",
    settling: "Master gewijzigd. De Pi wacht even tot de overdracht klaar is.",
    queued: "Overdracht aangevraagd…",
    requesting: "De Pi vraagt de rol terug. Poging " + m?.attempts + " van 3.",
    failed: "Na 3 pogingen nog geen bevestiging. Controleer de speler en probeer opnieuw."
  };
  $("masterInfo").textContent = m ? messages[m.phase] :
    state?.obc ? "Geen masterstatus. Controleer of de bridge is bijgewerkt en met --ableton-master draait." :
      "Geen verbinding met de bridge.";
  $("masterInfo").classList.toggle("warning", m?.phase === "failed");
}

function render(data) {
  const first = state === null;
  state = data;
  const {obc, link, players, sent, error} = data;
  $("console").hidden = false;
  $("login").hidden = true;
  $("lock").hidden = demo;
  lamp("connection", true, demo ? "Simulatie" : "Pi online");
  const eth = data.ethernet;
  const messages = {"no-carrier": "Geen kabel", missing: "Geen eth0",
    waiting: "Wacht op IP", unavailable: "Niet beschikbaar"};
  lamp("ethernet", eth ? !!eth.ip : null, eth?.ip || messages[eth?.state] || "Onbekend");
  lamp("obc", obc, obc ? "Online" : "Geen antwoord");
  lamp("carabiner", !!link, link ? "Online" : "Geen antwoord");
  $("bpm").textContent = link ? link.bpm.toFixed(2) : "—";
  $("peers").textContent = !link ? "Geen Link-data" :
    link.peers === 1 ? "1 peer" : link.peers + " peers";
  const conflict = players.some(p => p.id === 4);
  const notice = error ? "OBC meldt een fout. " + error :
    conflict ? "Speler 4 is bezet. Reserveer dit nummer voor de Pi." :
    !obc ? "Geen OSC-antwoord. Controleer beat-link-pi.service op de Pi." :
    !link ? "Carabiner is niet bereikbaar. Controleer de bridge op de Pi." :
    !link.peers ? "Geen andere Link-deelnemers. Zet Link aan en controleer het netwerk." : "";
  $("notice").textContent = notice;
  $("notice").hidden = !notice;
  renderPlayers(players, data.master);
  renderMaster();
  $("sent").textContent = [labels[sent.mode], sent.latency != null ? sent.latency + " ms" : ""]
    .filter(Boolean).join(" · ") || "Nog niets";
  if (first && !Object.keys(pending).length) resetDraft();
  if (!("mode" in pending)) selectMode(sent.mode);
  if (!("latency" in pending) && document.activeElement !== latency) latency.value = sent.latency ?? "";
  updateDraft();
}

function confirmAction(title, action) {
  const dialog = $("confirm");
  $("question").textContent = title;
  $("cancel").onclick = () => dialog.close();
  $("proceed").onclick = () => {
    dialog.close();
    action();
  };
  dialog.showModal();
  $("cancel").focus();
}

function askSync(player) {
  confirmAction("Sync " + (player.sync ? "uit" : "aan") + " op speler " + player.id + "?", () => {
    const current = state?.players.find(p => p.id === player.id);
    if (!current || current.name !== player.name || current.sync !== player.sync) {
      note("De speler is gewijzigd. Controleer de status.", true);
      return;
    }
    submit({player: player.id, sync: !player.sync});
  });
}

function masterError(message) {
  $("masterError").textContent = message;
  $("masterError").hidden = !message;
}

function askMaster(reclaim) {
  const {enabled, owner} = state.master_lock;
  const title = reclaim ? "De Pi nu master maken?" :
    enabled ? "Automatisch terugvragen uitzetten?" : "De Pi automatisch master maken?";
  confirmAction(title, () => {
    const current = state?.master_lock;
    if (!current || current.enabled !== enabled || current.owner !== owner ||
        (reclaim && $("reclaim").disabled)) {
      masterError("De status is gewijzigd. Controleer de master opnieuw.");
      return;
    }
    submit(reclaim ? {reclaim: true} : {master_lock: !enabled});
  });
}
$("masterLock").onclick = () => askMaster(false);
$("reclaim").onclick = () => askMaster(true);

async function submit(data) {
  if (sending || !state?.obc) return;
  const id = session;
  const master = "master_lock" in data || "reclaim" in data;
  if (master) masterError("");
  sending = true;
  renderMaster();
  for (const field of settings.querySelectorAll("fieldset")) field.disabled = true;
  updateDraft();
  try {
    if (demo) {
      if (data.player) mock.players.find(p => p.id === data.player).sync = data.sync;
      else if (master) changeDemoMaster(data);
      else Object.assign(mock.sent, data);
    } else {
      await api("control", data);
    }
    if (id !== session || master) return;
    if (!data.player) {
      if (state) Object.assign(state.sent, data);
      pending = {};
    }
    note(demo ? "Demo aangepast. Er is niets verstuurd." :
      data.player ? "Verzoek verzonden. Controleer Sync op de speler." : "Verzonden naar Open Beat Control.");
  } catch (error) {
    if (id === session) {
      const message = error.code ? error.message : "Geen antwoord. Controleer de status.";
      if (master) masterError(message);
      else note(message, true);
    }
  } finally {
    for (const field of settings.querySelectorAll("fieldset")) field.disabled = false;
    sending = false;
    renderMaster();
    updateDraft();
  }
}

settings.onsubmit = event => {
  event.preventDefault();
  if (!$("apply").disabled) submit({...pending});
};

async function poll(id) {
  if (id !== session) return;
  try {
    const data = await api("status");
    if (id !== session) return;
    render(data);
  } catch (error) {
    if (id !== session) return;
    if (error.code === 401 || !$("login").hidden) {
      showLogin(error.code ? error.message : "Geen verbinding met de Pi.");
      return;
    }
    state = null;
    lamp("connection", false, "Geen verbinding");
    lamp("obc", null, "Onbekend");
    lamp("ethernet", null, "Onbekend");
    lamp("carabiner", null, "Onbekend");
    $("notice").textContent = "Verbinding met de Pi verbroken. Opnieuw verbinden…";
    $("notice").hidden = false;
    $("bpm").textContent = $("peers").textContent = $("sent").textContent = "—";
    renderPlayers([], null);
    renderMaster();
    updateDraft();
  }
  setTimeout(() => poll(id), document.hidden || !state ? 2000 : 200);
}

$("loginForm").onsubmit = event => {
  event.preventDefault();
  token = $("key").value.trim();
  $("key").value = "";
  $("loginError").textContent = "";
  lamp("connection", null, "Verbinden");
  poll(++session);
};
$("lock").onclick = () => showLogin();

function resetDemo() {
  demoRequestAt = null;
  masterError("");
  mock = {obc: true, link: {bpm: 128, peers: 2}, master: 4, error: null,
    ethernet: {state: "link-local", ip: "169.254.22.40"},
    master_lock: {enabled: true, pi: 4, owner: 4, phase: "held", attempts: 0},
    sent: {mode: "bar", latency: 20},
    players: [
      {id: 1, name: "DJS-1000", bpm: 128, sync: true, beat: 1}
    ]};
  render(mock);
  resetDraft();
}

function changeDemoMaster(data) {
  const m = mock.master_lock;
  if ("master_lock" in data) m.enabled = data.master_lock;
  if (data.simulate) mock.master = m.owner = 1;
  m.attempts = 0;
  m.phase = m.owner === m.pi ? "held" : data.reclaim ? "queued" : m.enabled ? "settling" : "free";
  demoRequestAt = ["settling", "queued"].includes(m.phase) ? performance.now() + (data.reclaim ? 0 : 600) : null;
  render(mock);
}

if (demo) {
  $("simulate").onclick = () => changeDemoMaster({simulate: true});
  $("demoTag").hidden = $("demoReset").hidden = false;
  $("demoReset").onclick = resetDemo;
  $("foot").textContent = "DJS-1000 en Link-peers zijn gesimuleerd.";
  resetDemo();
  setInterval(() => {
    if (demoRequestAt !== null && performance.now() >= demoRequestAt) {
      const m = mock.master_lock;
      m.phase = "requesting";
      m.attempts = 1;
      if (performance.now() - demoRequestAt >= 900) {
        mock.master = m.owner = m.pi;
        m.phase = "held";
        demoRequestAt = null;
      }
    }
    for (const p of mock.players) {
      p.bpm = p.sync ? 128 : 124;
      p.beat = 1 + Math.floor(performance.now() * p.bpm / 60000) % 4;
    }
    render(mock);
  }, 125);
} else {
  showLogin();
}
