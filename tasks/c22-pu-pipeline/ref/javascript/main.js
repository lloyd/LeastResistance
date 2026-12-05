"use strict";
const pulse = require("./pulse");

const client = pulse.connect();
const out = [];
const last = new Map();
const mine = [];

for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f[0] === "") continue;
  const [op, ...a] = f;
  try {
    switch (op) {
      case "source":
        client.@@pu_open_source(«a[0]»);
        out.push("ok");
        break;
      case "map":
        client.@@pu_map(«a[0], a[1], Number(a[2]), Number(a[3])»);
        out.push("ok");
        break;
      case "filter":
        client.@@pu_filter(«a[0], a[1], Number(a[2]), Number(a[3])»);
        out.push("ok");
        break;
      case "window":
        client.@@pu_window(«a[0], a[1], Number(a[2])»);
        out.push("ok");
        break;
      case "debounce":
        client.@@pu_debounce(«a[0], a[1], Number(a[2])»);
        out.push("ok");
        break;
      case "merge":
        client.@@pu_merge(«a[0], a[1], a[2]»);
        out.push("ok");
        break;
      case "watch": {
        let id = 0;
        const watcher = (ev) => {
          out.push(`got ${id} ${ev.id} ${ev.tick} ${ev.value}`);
          last.set(id, ev.id);
          return true;
        };
        id = client.@@pu_subscribe(«a[0], watcher»);
        mine.push(id);
        out.push(`watching ${a[0]} as ${id}`);
        break;
      }
      case "publish":
        out.push(`published ${client.@@pu_publish(«a[0], Number(a[1])»)}`);
        break;
      case "run":
        out.push(`emitted ${client.@@pu_advance(«Number(a[0])»)}`);
        break;
    }
  } catch (e) {
    if (!(e instanceof pulse.LibError)) throw e;
    out.push(`error ${e.code}`);
  }
}
for (const sub of mine) {
  const acked = last.has(sub) ? client.@@pu_ack(«sub, last.get(sub)») : 0;
  out.push(`${sub} acked ${acked}`);
  client.@@pu_unsubscribe(«sub»);
  out.push(`${sub} closed`);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
