"use strict";
const cronicle = require("./cronicle");

function answer(client, res, text, length) {
  let date, windows;
  try {
    date = client.@@cr_parse_date(«text»);
  } catch (e) {
    if (e instanceof cronicle.Invalid) return "bad date";
    throw e;
  }
  try {
    windows = client.@@cr_free_windows(«res, date»);
  } catch (e) {
    if (e instanceof cronicle.NotFound || e instanceof cronicle.Invalid) return "no such resource";
    if (!(e instanceof cronicle.Blocked)) throw e;
    try {
      return `closed: ${client.@@cr_holiday(«date»)}`;
    } catch (e2) {
      if (e2 instanceof cronicle.NotFound) return "closed: rest";
      throw e2;
    }
  }
  const fit = windows.filter(([a, b]) => b - a >= length);
  if (fit.length > 0) {
    const base = fit[0][0] - (fit[0][0] % 1000);
    return "free: " + fit.map(([a, b]) => `${client.@@cr_format_time(«a - base»)}-${client.@@cr_format_time(«b - base»)}`).join(" ");
  }
  const start = client.@@cr_stamp(«client.@@cr_add_days(«date, 1»), 0»);
  try {
    return `full; next: ${client.@@cr_format_stamp(«client.@@cr_first_fit(«res, start, length»)»)}`;
  } catch (e) {
    if (e instanceof cronicle.NotFound) return "full; next: none";
    throw e;
  }
}

const client = cronicle.connect();
const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f.length === 3) out.push(answer(client, f[0], f[1], Number(f[2])));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
