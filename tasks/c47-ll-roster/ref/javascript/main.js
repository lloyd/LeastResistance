"use strict";
const liftlog = require("./liftlog");

const RANK = { owner: 0, admin: 1, member: 2 };

function roster(client, token, name) {
  let club;
  try {
    club = client.@@ll_club_find(«token, name»);
  } catch (e) {
    if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${name}: no such club`];
    throw e;
  }
  const rows = [];
  let cursor = "";
  do {
    let members;
    [members, cursor] = client.@@ll_club_members(«token, club.id, cursor, 50»);
    const ids = members.map((m) => m.athlete);
    const handles = new Map(client.@@ll_athletes_get_many(«token, ids»).map((a) => [a.id, a.handle]));
    for (const m of members) rows.push({ rank: RANK[m.role], handle: handles.get(m.athlete), role: m.role, since: m.since });
  } while (cursor !== "");
  // Plain string comparison: handles sort by code unit, as the spec's byte order asks.
  rows.sort((a, b) => a.rank - b.rank || (a.handle < b.handle ? -1 : a.handle > b.handle ? 1 : 0));
  return [`${name}: ${rows.length}`, ...rows.map((r) => `${r.role} ${r.handle} ${r.since}`)];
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
    if (f.length === 2 && f[0] === "club") out.push(...roster(client, token, f[1]));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
