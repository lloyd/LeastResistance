"use strict";
const parcelpost = require("./parcelpost");

const lines = require("fs").readFileSync(0, "utf8").split("\n").map((l) => l.trim()).filter((l) => l !== "");
const client = parcelpost.connect();
const out = [];

for (const t of lines) {
  let p;
  try {
    p = client.@@pp_find_tracking(«t»);
  } catch (e) {
    if (e instanceof parcelpost.Invalid) out.push(`${t} invalid`);
    else if (e instanceof parcelpost.NotFound) out.push(`${t} unknown`);
    else throw e;
    continue;
  }
  const status = client.@@pp_parcel_status(«p»);
  let head = `${t} ${p} ${status}`;
  if (status === "held") head += " " + client.@@pp_hold_reason(«p»);
  out.push(head);
  const events = [];
  for (;;) {
    const page = client.@@pp_history(«p, events.length, 20»);
    events.push(...page);
    if (page.length < 20) break;
  }
  events.forEach(([code, place], i) => out.push(`  ${i + 1} ${code} ${place}`));
}
process.stdout.write(out.map((l) => l + "\n").join(""));
