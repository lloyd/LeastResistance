"use strict";
const kvtape = require("./kvtape");

const client = kvtape.connect();
const out = [];

function readAll(tape, prefix) {
  const rows = [];
  let after = "";
  for (;;) {
    const page = client.@@scan(«tape, prefix, after, 100»);
    rows.push(...page);
    if (page.length < 100) return rows;
    after = page[page.length - 1][0];
  }
}

function merged(rule, cur, src) {
  switch (rule) {
    case "keep":
      return cur;
    case "take":
      return src;
    case "sum":
      return cur + src;
    default:
      return Math.max(cur, src);
  }
}

// Runs fn; a failure of the given kind becomes the returned label instead of a throw.
function attempt(fn, labels) {
  try {
    return { value: fn() };
  } catch (e) {
    if (e instanceof kvtape.LibError && labels[e.code]) return { label: labels[e.code] };
    throw e;
  }
}

function job(f) {
  const [cmd, src, dst, rule] = f;
  const prefix = f.length > 4 ? f[4] : "";
  const rows = attempt(() => readAll(src, prefix), { not_found: "missing", invalid: "invalid" });
  if (rows.label) {
    out.push(`${src} ${rows.label}`);
    return;
  }
  let have;
  const got = attempt(() => readAll(dst, prefix), { not_found: "missing", invalid: "invalid" });
  if (got.label === "invalid") {
    out.push(`${dst} invalid`);
    return;
  } else if (got.label === "missing") {
    client.@@create(«dst»);
    out.push(`created ${dst}`);
    have = new Map();
  } else {
    have = new Map(got.value);
  }
  let added = 0;
  let updated = 0;
  let same = 0;
  const taken = [];
  for (const [k, v] of rows.value) {
    if (!have.has(k)) {
      client.@@put(«dst, k, v»);
      added++;
    } else {
      const cur = have.get(k);
      const next = merged(rule, cur, v);
      if (next === cur) {
        same++;
      } else if (attempt(() => client.@@put(«dst, k, next»), { invalid: "rejected" }).label) {
        continue;
      } else {
        updated++;
      }
    }
    taken.push(k);
  }
  const dropped = added + updated > 0 ? client.@@compact(«dst») : 0;
  let text = `${cmd} ${src} ${dst} added ${added} updated ${updated} unchanged ${same} rejected ${rows.value.length - taken.length} dropped ${dropped}`;
  if (cmd === "drain") {
    for (const k of taken) client.@@remove(«src, k»);
    text += ` cleared ${taken.length > 0 ? client.@@compact(«src») : 0}`;
  }
  out.push(text);
}

for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter(Boolean);
  if (f.length > 0) job(f);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
