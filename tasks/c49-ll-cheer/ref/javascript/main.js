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

// Every item of a paged list; fetch takes a cursor and returns a page.
function readAll(fetch) {
  const items = [];
  let cursor = "";
  do {
    let page;
    [page, cursor] = fetch(cursor);
    items.push(...page);
  } while (cursor !== "");
  return items;
}

function cheer(client, token, me, cheered, name, day) {
  let club;
  try {
    club = client.@@ll_club_find(«token, name»);
  } catch (e) {
    if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${name}: no such club`];
    throw e;
  }
  const members = readAll((cursor) => client.@@ll_club_members(«token, club.id, cursor, 50»));
  const others = members.map((m) => m.athlete).filter((a) => a !== me);
  if (others.length === members.length) return [`${name}: not a member`];
  const handles = new Map();
  for (const ids of chunks(others, 50)) {
    for (const a of client.@@ll_athletes_get_many(«token, ids»)) handles.set(a.id, a.handle);
  }
  const todo = [];
  for (const athlete of others) {
    try {
      const records = readAll((cursor) => client.@@ll_records_since(«token, athlete, day, cursor, 50»));
      todo.push([athlete, records.filter((r) => !cheered.has(r.id))]);
    } catch (e) {
      if (!(e instanceof liftlog.Denied)) throw e;
      todo.push([athlete, null]);
    }
  }
  const wanted = new Set();
  for (const [, records] of todo) for (const r of records || []) wanted.add(r.exercise);
  const names = new Map();
  for (const ids of chunks([...wanted].sort((a, b) => a - b), 50)) {
    for (const e of client.@@ll_exercises_get_many(«token, ids»)) names.set(e.id, e.name);
  }
  const out = [];
  let posted = 0;
  for (const [athlete, records] of todo) {
    if (records === null) {
      out.push(`${handles.get(athlete)} private`);
      continue;
    }
    for (const r of records) {
      const exercise = names.get(r.exercise);
      const text = `Nice ${exercise}: ${kg(r.grams)} kg x ${r.reps}`;
      client.@@ll_comment_post(«token, "record", r.id, text»);
      cheered.add(r.id);
      posted++;
      out.push(`${handles.get(athlete)} ${exercise} ${kg(r.grams)} x ${r.reps}`);
    }
  }
  out.push(`${name}: ${posted} new`);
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
  const me = client.@@ll_whoami(«token»);
  const mine = readAll((cursor) => client.@@ll_comments_by(«token, me, cursor, 50»));
  const cheered = new Set(mine.filter((k) => k.kind === "record").map((k) => k.target));
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f.length === 3 && f[0] === "cheer") out.push(...cheer(client, token, me, cheered, f[1], Number(f[2])));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
