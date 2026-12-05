"use strict";
const liftlog = require("./liftlog");

const MAX_DAY = 100000;

function pages(fn) {
  const items = [];
  let cursor = "";
  do {
    let page;
    [page, cursor] = fn(cursor);
    items.push(...page);
  } while (cursor !== "");
  return items;
}

const byString = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

function shift(client, token, me, first, last, n) {
  const head = `shift ${first} ${last} ${n}`;
  let todo;
  try {
    todo = pages((cursor) => client.@@ll_workouts_list(«token, me, first, last, cursor, 50»));
  } catch (e) {
    if (e instanceof liftlog.Invalid) return [`${head}: bad range`];
    throw e;
  }
  // Where each workout that could clash is now: those being moved and those
  // already on a day they could move to.
  const at = new Map(todo.map((w) => [w.id, { day: w.day, title: w.title }]));
  const lo = Math.max(0, first + n);
  const hi = Math.min(MAX_DAY, last + n);
  if (lo <= hi) {
    for (const w of pages((cursor) => client.@@ll_workouts_list(«token, me, lo, hi, cursor, 50»))) {
      at.set(w.id, { day: w.day, title: w.title });
    }
  }
  todo.sort((a, b) => (a.day - b.day || a.id - b.id) * (n > 0 ? -1 : 1));
  const out = [];
  let moved = 0;
  for (const w of todo) {
    const to = w.day + n;
    if (to < 0 || to > MAX_DAY) {
      out.push(`kept ${w.id}: bad day`);
      continue;
    }
    let clash = 0;
    for (const [k, x] of at) {
      if (k !== w.id && x.day === to && x.title === w.title && (clash === 0 || k < clash)) clash = k;
    }
    if (clash !== 0) {
      out.push(`kept ${w.id}: clash with ${clash}`);
      continue;
    }
    client.@@ll_workout_move(«token, w.id, to»);
    at.get(w.id).day = to;
    moved++;
    out.push(`moved ${w.id} ${w.day} to ${to}`);
  }
  out.push(`${head}: ${moved} moved, ${todo.length - moved} kept`);
  return out;
}

function setTags(client, token, me, key, tags) {
  let w;
  try {
    w = client.@@ll_workout_find(«token, me, key»);
  } catch (e) {
    if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${key}: no such workout`];
    throw e;
  }
  const want = new Set(tags);
  if (want.size > 8) return [`${key}: too many tags`];
  const have = new Set(client.@@ll_workout_tags(«token, w.id»));
  const changes = [];
  // Removing first keeps the workout under its limit of 8 tags.
  for (const t of [...have].filter((x) => !want.has(x)).sort(byString)) {
    client.@@ll_workout_untag(«token, w.id, t»);
    changes.push(`-${t}`);
  }
  for (const t of [...want].filter((x) => !have.has(x)).sort(byString)) {
    client.@@ll_workout_tag(«token, w.id, t»);
    changes.push(`+${t}`);
  }
  return [`${key}: ${changes.length > 0 ? changes.join(" ") : "unchanged"}`];
}

function retag(client, token, me, old, neu) {
  // Read them all first: untagging shrinks the list under its cursors.
  const tagged = pages((cursor) => client.@@ll_workouts_tagged(«token, me, old, cursor, 50»));
  for (const w of tagged) {
    client.@@ll_workout_untag(«token, w.id, old»);
    try {
      client.@@ll_workout_tag(«token, w.id, neu»);
    } catch (e) {
      if (!(e instanceof liftlog.Conflict)) throw e;
    }
  }
  return [`retag ${old} ${neu}: ${tagged.length} workouts`];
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
  const me = client.@@ll_whoami(«token»);
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "shift") out.push(...shift(client, token, me, Number(f[1]), Number(f[2]), Number(f[3])));
    else if (f[0] === "tags") out.push(...setTags(client, token, me, f[1], f.slice(2)));
    else if (f[0] === "retag") out.push(...retag(client, token, me, f[1], f[2]));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
