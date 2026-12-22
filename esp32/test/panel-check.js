// Appended to the extracted script for a local file test only. No network calls.
(async () => {
  function check(condition, name) {
    if (!condition) throw new Error(name);
  }
  const commands = [];
  window.fetch = async (url, opts) => {
    check(url === "/api/control", "unexpected request");
    commands.push(JSON.parse(opts.body));
    return {ok: true, json: async () => ({sent: true})};
  };
  const deck = {id: 1, name: "DJS-1000", bpm: null, sync: null};
  const data = {
    obc: true, link: {peers: 2, bpm: 128.25, beat: 3}, players: [deck],
    master: 4, master_lock: {phase: "held", attempts: 0}, error: "",
    sent: {mode: "bar", latency: 20}, ip: "169.254.8.202", linkRx: 4128, linkTx: 2345,
    statusRx: 0, beatRx: 0, transmitting: true, tx: 1549, heap: 145090
  };
  render(data);
  const hits = () => [...document.querySelectorAll("#beats .hit")].map(el => el.textContent).join("");
  const text = id => document.getElementById(id).textContent;
  check(hits() === "3" && text("tx") === "1549" && text("output") === "Actief", "Link output");
  check(text("sync") === "Sync —" && text("deckBpm") === "—", "unknown feedback");
  check(text("sent") === "Maat · 20 ms" && text("bpm") === "128.25", "UTF-8 values");
  check(document.documentElement.scrollWidth <= innerWidth, "horizontal overflow");
  $("retry").click();
  $("proceed").click();
  check(commands[0]?.player === 1 && commands[0]?.sync === true, "sync request");
  await new Promise(resolve => setTimeout(resolve, 0));
  deck.sync = true;
  deck.bpm = 90;
  data.statusRx = 1;
  data.link = {peers: 2, bpm: 124, beat: 4};
  render(data);
  check(hits() === "4" && text("bpm") === "124.00" && text("deckBpm") === "90.00", "clock independence");
  check(text("sync") === "Sync aan" && $("retry").hidden, "sync confirmation");
  document.querySelector('[data-step="-1"]').click();
  render(data);
  check(latency.value === "19" && !$("apply").disabled, "preserve draft");
  $("apply").click();
  check(commands[1]?.latency === 19, "save latency");
  data.players = [];
  data.master = null;
  data.master_lock.phase = "waiting";
  data.transmitting = false;
  render(data);
  check(hits() === "4" && $("deck").hidden && text("output") === "Wachten", "no DJS");
  data.link = {peers: 0, bpm: 0, beat: 0};
  render(data);
  check(!hits() && text("bpm") === "—", "no Link");
  render(null);
  check(text("tx") === "—" && text("ip") === "—", "disconnect");
  $("lock").click();
  check(!$("login").hidden && $("console").hidden, "lock");
  parent.document.documentElement.dataset.test = "passed";
})().catch(error => { parent.document.body.textContent = error.stack; });
