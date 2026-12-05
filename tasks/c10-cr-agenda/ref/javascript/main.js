"use strict";
const cronicle = require("./cronicle");

const PAGE = 20;

function agenda(client, res, a, b) {
  let first, last;
  try {
    first = client.@@cr_parse_date(«a»);
    last = client.@@cr_parse_date(«b»);
  } catch (e) {
    if (e instanceof cronicle.Invalid) return ["bad date"];
    throw e;
  }
  const since = client.@@cr_stamp(«first, 0»);
  const till = client.@@cr_stamp(«last, 999») + 1;
  if (till < since) return ["bad range"];
  const rows = [];
  let at = since;
  try {
    for (;;) {
      const page = client.@@cr_bookings(«res, at, till, PAGE»);
      rows.push(...page);
      if (page.length < PAGE) break;
      at = page[page.length - 1].start + 1;
    }
  } catch (e) {
    if (e instanceof cronicle.NotFound || e instanceof cronicle.Invalid) return ["no such resource"];
    throw e;
  }
  const out = [];
  for (const bk of rows) {
    const day = client.@@cr_stamp_date(«bk.start»);
    const base = bk.start - (bk.start % 1000);
    let weekday;
    try {
      weekday = `w${client.@@cr_weekday(«day»)}`;
    } catch (e) {
      if (!(e instanceof cronicle.Outside)) throw e;
      weekday = "fold";
    }
    const start = client.@@cr_format_time(«bk.start - base»);
    const stop = client.@@cr_format_time(«bk.stop - base»);
    out.push(`${client.@@cr_format_date(«day»)} ${weekday} ${start}-${stop} ${bk.who} #${bk.id}`);
  }
  out.push(`total ${rows.length}`);
  return out;
}

const client = cronicle.connect();
const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f.length === 3) out.push(...agenda(client, f[0], f[1], f[2]));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
