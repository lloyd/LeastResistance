"use strict";
const pulse = require("./pulse");

const PAGE = 100;
const client = pulse.connect();

function countEvents(read) {
  let after = 0;
  let n = 0;
  for (;;) {
    const page = read(after);
    n += page.length;
    if (page.length < PAGE) return n;
    after = page[page.length - 1].id;
  }
}

const on = new Map();
for (const sub of client.@@pu_subscriptions()) {
  const target = client.@@pu_target(«sub»);
  if (!on.has(target)) on.set(target, []);
  on.get(target).push(sub);
}

const seen = new Map();
let names = null;

function report(name) {
  if (seen.has(name)) return seen.get(name);
  let lines;
  try {
    const kind = client.@@pu_kind(«name»);
    let head = `${name} ${kind}`;
    if (kind !== "source") head += " from " + client.@@pu_parents(«name»).join(" ");
    lines = [`${head} emitted ${client.@@pu_emitted(«name»)}`];
    if (kind === "source") {
      let start = 0;
      for (;;) {
        const page = client.@@pu_scheduled(«name, start, PAGE»);
        start += page.length;
        if (page.length < PAGE) break;
      }
      lines.push(`  scheduled ${start}`);
    }
    for (const sub of on.get(name) || []) {
      const p = countEvents((after) => client.@@pu_pending(«sub, after, PAGE»));
      const d = countEvents((after) => client.@@pu_dead_letters(«sub, after, PAGE»));
      const b = countEvents((after) => client.@@pu_backlog(«sub, after, PAGE»));
      lines.push(`  sub ${sub} pending ${p} dead ${d} backlog ${b}`);
    }
  } catch (e) {
    if (e instanceof pulse.NotFound) lines = [`${name} missing`];
    else if (e instanceof pulse.Invalid) lines = [`${name} invalid`];
    else throw e;
  }
  seen.set(name, lines);
  return lines;
}

const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const q = line.trim();
  if (q === "*") {
    if (names === null) names = client.@@pu_streams();
    for (const name of names) out.push(...report(name));
  } else if (q !== "") {
    out.push(...report(q));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
