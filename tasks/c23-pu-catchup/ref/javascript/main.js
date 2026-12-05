"use strict";
const pulse = require("./pulse");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const client = pulse.connect();
const out = [];
const attached = [];

for (const line of lines.slice(0, -1)) {
  const [sub, floor] = line.trim().split(/\s+/).map(Number);
  const tally = { handled: 0, rejected: 0, total: 0, top: null };
  const handler = (ev) => {
    if (ev.value < floor) {
      tally.rejected++;
      return false;
    }
    tally.handled++;
    tally.total += ev.value;
    tally.top = ev.id;
    return true;
  };
  try {
    const n = client.@@pu_attach(«sub, handler»);
    attached.push([sub, tally]);
    out.push(`${sub} attached ${n}`);
  } catch (e) {
    if (e instanceof pulse.NotFound) out.push(`${sub} missing`);
    else if (e instanceof pulse.Conflict) out.push(`${sub} busy`);
    else throw e;
  }
}
const until = Number(lines[lines.length - 1].trim().split(/\s+/)[1]);
try {
  out.push(`clock ${until} emitted ${client.@@pu_advance_to(«until»)}`);
} catch (e) {
  if (!(e instanceof pulse.Invalid)) throw e;
  out.push(`cannot advance to ${until}`);
}
for (const [sub, t] of attached) {
  const acked = t.top === null ? 0 : client.@@pu_ack(«sub, t.top»);
  out.push(`${sub} handled ${t.handled} rejected ${t.rejected} sum ${t.total} acked ${acked}`);
  client.@@pu_detach(«sub»);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
