"use strict";

const $ = id => document.getElementById(id);
const latency = $("latency");
let token = "", session = 0, state = null, dirty = false, sending = false;

function lamp(id, value, text) {
  $(id).textContent = text;
  $(id).className = "lamp" + (value == null ? "" : value ? " good" : " warning");
}

function message(id, text) {
  $(id).textContent = text;
  $(id).hidden = !text;
}

function showLogin(error = "") {
  ++session;
  token = "";
  state = null;
  dirty = sending = false;
  $("confirm").close();
  $("console").hidden = $("lock").hidden = true;
  $("login").hidden = false;
  $("loginForm").reset();
  $("loginError").textContent = error;
  $("result").textContent = "";
  message("masterError", "");
  lamp("connection", null, "Vergrendeld");
}

async function api(body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 3000);
  try {
    const headers = {Authorization: "Bearer " + token};
    if (body) headers["Content-Type"] = "application/json";
    const response = await fetch(body ? "/api/control" : "/api/status", {
      method: body ? "POST" : "GET", headers, cache: "no-store",
      body: body && JSON.stringify(body), signal: controller.signal
    });
    const data = await response.json();
    if (!response.ok) {
      const error = new Error(data.error || "Onbekende fout op de ESP32.");
      error.code = response.status;
      throw error;
    }
    return data;
  } finally {
    clearTimeout(timer);
  }
}

function controls() {
  const retryMaster = state?.master_lock.phase === "failed";
  const retrySync = state?.master === 4 && state.players[0]?.sync !== true;
  $("retry").hidden = !retryMaster && !retrySync;
  $("retry").textContent = retryMaster ? "Master terugvragen" : "Sync opnieuw aanvragen";
  $("retry").disabled = sending || !state?.obc;
  $("reset").disabled = sending || !dirty;
  $("apply").disabled = sending || !state?.obc || !dirty || !latency.validity.valid || !latency.value;
  $("settings").querySelector(".latency").disabled = sending;
}

function render(data) {
  state = data;
  const link = data?.link;
  const deck = data?.players[0];
  const phase = data?.master_lock.phase;
  const active = !!link?.peers && !!link.beat;
  $("console").hidden = $("lock").hidden = false;
  $("login").hidden = true;
  lamp("connection", !!data, data ? "ESP32 online" : "Offline");
  lamp("ethernet", data?.obc, !data ? "—" : data.obc ? "Online" : "Wachten");
  lamp("link", data && active, !data ? "—" : active ? "Verbonden" : link?.peers ? "Geen klok" : "Geen peers");
  $("bpm").textContent = active ? link.bpm.toFixed(2) : "—";
  $("peers").textContent = !link ? "—" : link.peers === 1 ? "1 peer" : link.peers + " peers";
  const beat = active ? link.beat : 0;
  Array.from($("beats").children).forEach((el, i) => el.classList.toggle("hit", i + 1 === beat));
  $("beats").setAttribute("aria-label", beat ? "Ableton Link · tel " + beat : "Geen Link-klok");
  message("notice", data ? data.error : "Verbinding met de ESP32 verbroken. Opnieuw verbinden…");
  $("count").textContent = !data ? "—" : deck ? "1 speler" : "0 spelers";
  $("empty").hidden = !!deck || !data;
  $("deck").hidden = !deck;
  $("feedback").textContent = deck?.sync != null ? "Status actueel" :
    data?.statusRx ? "Status verlopen" : "Geen statusbericht";
  $("deckBpm").textContent = deck?.bpm == null ? "—" : deck.bpm.toFixed(2);
  $("sync").textContent = deck?.sync == null ? "Sync —" : deck.sync ? "Sync aan" : "Sync uit";
  $("sync").classList.toggle("on", deck?.sync === true);
  $("owner").textContent = data?.master === 4 ? "ESP32 · Ableton Link" :
    data?.master === 1 ? "DJS-1000" : "—";
  lamp("output", data?.transmitting || null, !data ? "—" : data.transmitting ? "Actief" : "Wachten");
  $("tx").textContent = data?.tx ?? "—";
  const messages = {
    held: deck?.sync === true ? "De DJS-1000 meldt dat Sync aan staat." :
      deck?.sync === false ? "De DJS meldt Sync uit. Controleer PRO DJ LINK en SYNC op de speler." :
      "Geen bevestiging van de DJS. Controleer SYNC op de speler.",
    settling: "De ESP32 meldt zich aan als master.",
    requesting: "De ESP32 vraagt de masterrol terug. Poging " + data?.master_lock.attempts + " van 3.",
    failed: "Geen overdracht bevestigd. De ESP32 probeert het straks opnieuw."
  };
  message("masterInfo", messages[phase] || "");
  $("ip").textContent = data?.ip || "—";
  $("linkTraffic").textContent = data?.ip ? data.linkRx + " in · " + data.linkTx + " uit" : "—";
  $("statusRx").textContent = data?.statusRx ?? "—";
  $("beatRx").textContent = data?.beatRx ?? "—";
  $("heap").textContent = data ? Math.floor(data.heap / 1024) + " KiB" : "—";
  $("sent").textContent = data ? "Maat · " + data.sent.latency + " ms" : "—";
  if (!dirty && document.activeElement !== latency) latency.value = data?.sent.latency ?? "";
  controls();
}

async function submit(body) {
  if (sending || !state?.obc) return;
  const id = session;
  const settings = "latency" in body;
  sending = true;
  controls();
  message("masterError", "");
  try {
    await api(body);
    if (id !== session) return;
    if (settings) {
      dirty = false;
      $("result").textContent = "Verzonden naar de ESP32.";
    }
  } catch (error) {
    if (id !== session) return;
    if (error.code === 401) return showLogin(error.message);
    const msg = error.code ? error.message : "Geen antwoord. Controleer de status.";
    if (settings) $("result").textContent = msg;
    else message("masterError", msg);
  } finally {
    if (id === session) {
      sending = false;
      controls();
    }
  }
}

$("retry").onclick = () => {
  const reclaim = state.master_lock.phase === "failed";
  $("question").textContent = reclaim ? "Masterrol terugvragen?" : "Sync op de DJS-1000 aanvragen?";
  $("proceed").onclick = () => {
    $("confirm").close();
    if ($("retry").hidden || reclaim !== (state?.master_lock.phase === "failed")) return;
    submit(reclaim ? {reclaim: true} : {player: 1, sync: true});
  };
  $("confirm").showModal();
  $("cancel").focus();
};
$("cancel").onclick = () => $("confirm").close();
function edit() {
  dirty = true;
  $("result").textContent = "";
  controls();
}
latency.oninput = edit;
for (const button of document.querySelectorAll("[data-step]")) {
  button.onclick = () => {
    const current = latency.value === "" ? 20 : latency.valueAsNumber;
    latency.value = Math.max(0, Math.min(500, Math.round(current) + Number(button.dataset.step)));
    edit();
  };
}
$("reset").onclick = () => {
  latency.value = state?.sent.latency ?? "";
  dirty = false;
  $("result").textContent = "";
  controls();
};
$("settings").onsubmit = event => {
  event.preventDefault();
  if (!$("apply").disabled) submit({latency: latency.valueAsNumber});
};

async function poll(id) {
  if (id !== session) return;
  try {
    const data = await api();
    if (id !== session) return;
    render(data);
  } catch (error) {
    if (id !== session) return;
    if (error.code === 401 || !$("login").hidden)
      return showLogin(error.code ? error.message : "Geen verbinding met de ESP32.");
    render(null);
  }
  setTimeout(() => poll(id), document.hidden || !state ? 2000 : 140);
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
showLogin();
