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

function best(client, token, handle, first, last) {
  const head = `${handle} ${first}-${last}:`;
  let athlete;
  try {
    athlete = client.@@ll_athlete_find(«token, handle»);
  } catch (e) {
    if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${head} unknown`];
    throw e;
  }
  const workouts = [];
  let cursor = "";
  try {
    do {
      let page;
      [page, cursor] = client.@@ll_workouts_list(«token, athlete.id, first, last, cursor, 50»);
      workouts.push(...page);
    } while (cursor !== "");
  } catch (e) {
    if (e instanceof liftlog.Invalid) return [`${head} bad range`];
    if (e instanceof liftlog.Denied) return [`${head} private`];
    throw e;
  }
  const sets = [];
  for (const ids of chunks(workouts.filter((w) => w.sets > 0).map((w) => w.id), 20)) {
    sets.push(...client.@@ll_sets_for_workouts(«token, ids»));
  }
  const names = new Map();
  const exerciseIds = [...new Set(sets.map((s) => s.exercise))].sort((a, b) => a - b);
  for (const ids of chunks(exerciseIds, 50)) {
    for (const e of client.@@ll_exercises_get_many(«token, ids»)) names.set(e.id, e.name);
  }
  const top = new Map();
  let volume = 0;
  for (const s of sets) {
    const t = top.get(s.exercise) || { grams: -1, reps: 0, n: 0 };
    if (s.grams > t.grams || (s.grams === t.grams && s.reps > t.reps)) {
      t.grams = s.grams;
      t.reps = s.reps;
    }
    t.n++;
    top.set(s.exercise, t);
    volume += s.grams * s.reps;
  }
  const out = [`${head} ${workouts.length} workouts, ${sets.length} sets, ${kg(volume)} kg`];
  const order = [...top.keys()].sort((a, b) => (names.get(a) < names.get(b) ? -1 : names.get(a) > names.get(b) ? 1 : 0));
  for (const e of order) {
    const t = top.get(e);
    out.push(`- ${names.get(e)} ${kg(t.grams)} x ${t.reps}, ${t.n} sets`);
  }
  return out;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const [, handle, password] = lines[0].trim().split(/\s+/);
const client = liftlog.connect();
let token = null;
try {
  token = client.@@ll_login(«handle, password»);
} catch (e) {
  if (!(e instanceof liftlog.Denied)) throw e;
}
const out = [];
if (token === null) {
  out.push("login denied");
} else {
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f.length === 4 && f[0] === "best") out.push(...best(client, token, f[1], Number(f[2]), Number(f[3])));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
