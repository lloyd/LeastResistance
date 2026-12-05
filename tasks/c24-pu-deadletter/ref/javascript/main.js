"use strict";
const pulse = require("./pulse");

const PAGE = 100;
const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "").map((l) => l.trim().split(/\s+/));
const stream = lines[0][1];
const flaky = new Map(lines.filter((f) => f[0] === "flaky").map((f) => [Number(f[1]), Number(f[2])]));
const ticks = Number(lines.find((f) => f[0] === "run")[1]);
const rounds = Number(lines.find((f) => f[0] === "rounds")[1]);
const client = pulse.connect();
const out = [];
const tries = new Map();
let handled = 0;
let failed = 0;
let top = null;

const handler = (ev) => {
  tries.set(ev.id, (tries.get(ev.id) || 0) + 1);
  if (tries.get(ev.id) <= (flaky.get(ev.value) || 0)) {
    failed++;
    return false;
  }
  handled++;
  top = top === null ? ev.id : Math.max(top, ev.id);
  return true;
};

function main() {
  let sub;
  try {
    sub = client.@@pu_subscribe(«stream, handler»);
  } catch (e) {
    if (!(e instanceof pulse.LibError)) throw e;
    out.push(`error ${e.code}`);
    return;
  }
  out.push(`watching ${stream} as ${sub}`);
  const emitted = client.@@pu_advance(«ticks»);
  out.push(`run emitted ${emitted} handled ${handled} failed ${failed}`);
  let left = failed;
  for (let k = 1; k <= rounds && left > 0; k++) {
    const moved = client.@@pu_redrive(«sub»);
    left -= moved;
    out.push(`round ${k} moved ${moved} left ${left}`);
  }
  if (left > 0) {
    let after = 0;
    for (;;) {
      const page = client.@@pu_dead_letters(«sub, after, PAGE»);
      for (const e of page) out.push(`dead ${e.id} ${e.tick} ${e.value}`);
      if (page.length < PAGE) break;
      after = page[page.length - 1].id;
    }
    out.push(`purged ${client.@@pu_purge(«sub»)}`);
  }
  const acked = top === null ? 0 : client.@@pu_ack(«sub, top»);
  out.push(`acked ${acked}`);
  client.@@pu_unsubscribe(«sub»);
  out.push(`closed ${sub}`);
}

main();
process.stdout.write(out.map((x) => x + "\n").join(""));
