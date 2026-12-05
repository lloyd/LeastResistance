"use strict";
const pulse = require("./pulse");

const TRIES = 3;
const client = pulse.connect();
const on = new Map();
for (const sub of client.@@pu_subscriptions()) {
  const target = client.@@pu_target(«sub»);
  if (!on.has(target)) on.set(target, []);
  on.get(target).push(sub);
}
const out = [];

function visit(name, kids, seen, order) {
  seen.add(name);
  for (const child of kids) {
    if (!seen.has(child)) visit(child, client.@@pu_children(«child»), seen, order);
  }
  order.push(name);
}

function clean(sub) {
  const skipped = client.@@pu_skip_backlog(«sub»);
  let failed = 0;
  const handler = (ev) => {
    if (ev.value >= 0) return true;
    failed++;
    return false;
  };
  client.@@pu_attach(«sub, handler»);
  let moved = null;
  for (let k = 0; k < TRIES && moved === null; k++) {
    try {
      moved = client.@@pu_redrive(«sub»);
    } catch (e) {
      if (!(e instanceof pulse.Retryable)) throw e;
    }
  }
  const purged = moved === null || failed > 0 ? client.@@pu_purge(«sub») : 0;
  const acked = client.@@pu_ack(«sub, Number.MAX_SAFE_INTEGER»);
  client.@@pu_unsubscribe(«sub»);
  const how = moved === null ? "stalled" : `redriven ${moved}`;
  return `  sub ${sub} skipped ${skipped} ${how} purged ${purged} acked ${acked}`;
}

for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const name = line.trim();
  if (name === "") continue;
  let kids;
  try {
    kids = client.@@pu_children(«name»);
  } catch (e) {
    if (e instanceof pulse.NotFound) out.push(`${name} missing`);
    else if (e instanceof pulse.Invalid) out.push(`${name} invalid`);
    else throw e;
    continue;
  }
  out.push(`teardown ${name}`);
  const order = [];
  visit(name, kids, new Set(), order);
  for (const stream of order) {
    for (const sub of on.get(stream) || []) out.push(clean(sub));
    client.@@pu_drop_stream(«stream»);
    out.push(`  dropped ${stream}`);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
