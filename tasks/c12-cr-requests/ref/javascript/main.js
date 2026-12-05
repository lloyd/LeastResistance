"use strict";
const cronicle = require("./cronicle");

const REASONS = { invalid: "invalid", not_found: "missing", blocked: "blocked", conflict: "taken" };

function startOf(client, date, time) {
  return client.@@cr_stamp(«client.@@cr_parse_date(«date»), client.@@cr_parse_time(«time»)»);
}

function bookOrBump(client, op, res, s, length, who) {
  try {
    return `#${client.@@cr_book(«res, s, s + length, who»)}`;
  } catch (e) {
    if (!(e instanceof cronicle.Conflict) || op === "book") throw e;
  }
  let found;
  try {
    found = client.@@cr_first_fit(«res, s, length»);
  } catch (e) {
    if (e instanceof cronicle.NotFound) return "taken";
    throw e;
  }
  if (Math.floor(found / 1000) !== Math.floor(s / 1000)) return "taken";
  const id = client.@@cr_book(«res, found, found + length, who»);
  return `#${id} at ${client.@@cr_format_time(«found % 1000»)}`;
}

function request(client, f) {
  switch (f[0]) {
    case "book":
    case "bump":
      return bookOrBump(client, f[0], f[1], startOf(client, f[2], f[3]), Number(f[4]), f[5]);
    case "cancel":
      client.@@cr_cancel(«Number(f[1])»);
      return `cancelled #${f[1]}`;
    case "move":
      client.@@cr_move(«Number(f[1]), startOf(client, f[2], f[3])»);
      return `moved #${f[1]}`;
    case "shift": {
      const bk = client.@@cr_booking(«Number(f[1])»);
      const day = client.@@cr_add_days(«client.@@cr_stamp_date(«bk.start»), Number(f[2])»);
      client.@@cr_move(«bk.id, client.@@cr_stamp(«day, bk.start % 1000»)»);
      return `moved #${bk.id} to ${client.@@cr_format_date(«day»)}`;
    }
    case "show": {
      const bk = client.@@cr_booking(«Number(f[1])»);
      const base = bk.start - (bk.start % 1000);
      const date = client.@@cr_format_date(«client.@@cr_stamp_date(«bk.start»)»);
      const start = client.@@cr_format_time(«bk.start - base»);
      const stop = client.@@cr_format_time(«bk.stop - base»);
      return `#${bk.id} ${bk.resource} ${date} ${start}-${stop} ${bk.who}`;
    }
    default:
      return null;
  }
}

const client = cronicle.connect();
const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter(Boolean);
  if (f.length === 0) continue;
  let r;
  try {
    r = request(client, f);
  } catch (e) {
    if (!(e instanceof cronicle.LibError)) throw e;
    r = REASONS[e.code];
  }
  if (r !== null) out.push(r);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
