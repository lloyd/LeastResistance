"use strict";
const kvtape = require("./kvtape");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const client = kvtape.connect();
const out = [];
const tapes = [];

for (const name of lines[0].trim().split(/\s+/).slice(1)) {
  try {
    client.@@open(«name»);
    tapes.push(name);
  } catch (e) {
    if (e instanceof kvtape.NotFound) out.push(`${name} missing`);
    else if (e instanceof kvtape.Invalid) out.push(`${name} invalid`);
    else throw e;
  }
}

// Keys are ASCII, so UTF-16 order is byte order; localeCompare is not.
const byBytes = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

for (const line of lines.slice(1)) {
  const f = line.trim().split(/\s+/);
  const prefix = f.length > 1 ? f[1] : "";
  const totals = new Map();
  for (const tape of tapes) {
    let after = "";
    for (;;) {
      const page = client.@@scan(«tape, prefix, after, 100»);
      for (const [k, v] of page) {
        const t = totals.get(k) || [0, 0];
        totals.set(k, [t[0] + v, t[1] + 1]);
      }
      if (page.length < 100) break;
      after = page[page.length - 1][0];
    }
  }
  let grand = 0;
  for (const k of [...totals.keys()].sort(byBytes)) {
    const [s, n] = totals.get(k);
    out.push(`${k} ${s} ${n}`);
    grand += s;
  }
  out.push(`matched ${totals.size} total ${grand}`);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
