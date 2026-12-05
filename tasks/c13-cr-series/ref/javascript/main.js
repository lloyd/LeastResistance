"use strict";
const cronicle = require("./cronicle");

const PAGE = 20;

function series(client, f) {
  const [res, count, length, who, rule] = [f[1], Number(f[3]), Number(f[5]), f[6], f.slice(7).join(" ")];
  let minute, dates;
  try {
    const first = client.@@cr_parse_date(«f[2]»);
    minute = client.@@cr_parse_time(«f[4]»);
    dates = client.@@cr_occurrences(«rule, first, count»);
  } catch (e) {
    if (e instanceof cronicle.Invalid) return ["invalid"];
    throw e;
  }
  const out = [];
  let booked = 0;
  for (const d of dates) {
    try {
      const s = client.@@cr_stamp(«d, minute»);
      const id = client.@@cr_book(«res, s, s + length, who»);
      out.push(`${client.@@cr_format_date(«d»)} #${id}`);
      booked++;
    } catch (e) {
      if (e instanceof cronicle.Blocked) out.push(`${client.@@cr_format_date(«d»)} closed`);
      else if (e instanceof cronicle.Conflict) out.push(`${client.@@cr_format_date(«d»)} taken`);
      else if (e instanceof cronicle.Invalid) return ["invalid"];
      else if (e instanceof cronicle.NotFound) return ["missing"];
      else throw e;
    }
  }
  out.push(`booked ${booked} of ${dates.length}`);
  return out;
}

function clear(client, res, who, a, b) {
  let n = 0;
  try {
    const since = client.@@cr_stamp(«client.@@cr_parse_date(«a»), 0»);
    const till = client.@@cr_stamp(«client.@@cr_parse_date(«b»), 999») + 1;
    for (let at = since; ;) {
      const page = client.@@cr_bookings(«res, at, till, PAGE»);
      for (const bk of page) {
        if (bk.who === who) {
          client.@@cr_cancel(«bk.id»);
          n++;
        }
      }
      if (page.length < PAGE) break;
      at = page[page.length - 1].start + 1;
    }
  } catch (e) {
    if (e instanceof cronicle.Invalid) return ["invalid"];
    if (e instanceof cronicle.NotFound) return ["missing"];
    throw e;
  }
  return [`cleared ${n}`];
}

const client = cronicle.connect();
const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f.length >= 8 && f[0] === "series") out.push(...series(client, f));
  else if (f.length === 5 && f[0] === "clear") out.push(...clear(client, f[1], f[2], f[3], f[4]));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
