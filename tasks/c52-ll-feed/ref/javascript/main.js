"use strict";
const liftlog = require("./liftlog");

function kg(grams) {
  return `${Math.floor(grams / 1000)}.${String(grams % 1000).padStart(3, "0")}`;
}

function chunks(xs, n) {
  const out = [];
  for (let i = 0; i < xs.length; i += n) out.push(xs.slice(i, i + n));
  return out;
}

function digest(client, token, day, out) {
  const workouts = [];
  let cursor = "";
  for (;;) {
    let page;
    [page, cursor] = client.@@ll_feed(«token, cursor, 50»);
    workouts.push(...page.filter((w) => w.day >= day));
    // The feed runs latest first, so nothing after this page is recent enough.
    if (cursor === "" || page[page.length - 1].day < day) break;
  }
  const sets = [];
  for (const ids of chunks(workouts.filter((w) => w.sets > 0).map((w) => w.id), 20)) {
    sets.push(...client.@@ll_sets_for_workouts(«token, ids»));
  }
  const handles = new Map();
  const names = new Map();
  const athleteIds = [...new Set(workouts.map((w) => w.athlete))].sort((a, b) => a - b);
  for (const ids of chunks(athleteIds, 50)) {
    for (const a of client.@@ll_athletes_get_many(«token, ids»)) handles.set(a.id, a.handle);
  }
  const exerciseIds = [...new Set(sets.map((s) => s.exercise))].sort((a, b) => a - b);
  for (const ids of chunks(exerciseIds, 50)) {
    for (const e of client.@@ll_exercises_get_many(«token, ids»)) names.set(e.id, e.name);
  }
  const owner = new Map(workouts.map((w) => [w.id, w.athlete]));
  const stats = new Map();
  for (const w of workouts) {
    if (!stats.has(w.athlete)) stats.set(w.athlete, { workouts: 0, sets: 0, volume: 0, top: null });
    stats.get(w.athlete).workouts++;
  }
  for (const s of sets) {
    const st = stats.get(owner.get(s.workout));
    st.sets++;
    st.volume += s.grams * s.reps;
    const t = st.top;
    if (t === null || s.grams > t.grams || (s.grams === t.grams && (s.reps > t.reps || (s.reps === t.reps && s.id < t.id)))) {
      st.top = s;
    }
  }
  out.push(`digest ${day}: ${workouts.length} workouts from ${stats.size} athletes`);
  const order = [...stats.keys()].sort((a, b) => {
    const d = stats.get(b).volume - stats.get(a).volume;
    if (d !== 0) return d;
    const ha = handles.get(a);
    const hb = handles.get(b);
    return ha < hb ? -1 : ha > hb ? 1 : 0;
  });
  for (const a of order) {
    const st = stats.get(a);
    let line = `${handles.get(a)} ${st.workouts} workouts, ${st.sets} sets, ${kg(st.volume)} kg`;
    if (st.top !== null) line += `, best ${names.get(st.top.exercise)} ${kg(st.top.grams)} x ${st.top.reps}`;
    out.push(line);
  }
}

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const [, handle, password] = lines[0].trim().split(/\s+/);
const client = liftlog.connect();
const out = [];
let token = null;
try {
  token = client.@@ll_login(«handle, password»);
} catch (e) {
  if (!(e instanceof liftlog.Denied)) throw e;
  out.push("login denied");
}
if (token !== null) {
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f.length === 2 && f[0] === "digest") digest(client, token, Number(f[1]), out);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
