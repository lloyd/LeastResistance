"use strict";
const parcelpost = require("./parcelpost");

const ORDER = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"];

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "")
  .map((l) => l.trim().split(/\s+/));
const client = parcelpost.connect();
const out = [];
const found = new Map();
const status = new Map();
const touched = [];

for (const f of lines) {
  const t = f[0];
  if (!found.has(t)) {
    try {
      found.set(t, client.@@pp_find_tracking(«t»));
    } catch (e) {
      if (e instanceof parcelpost.Invalid) found.set(t, "invalid");
      else if (e instanceof parcelpost.NotFound) found.set(t, "unknown");
      else throw e;
    }
  }
  const p = found.get(t);
  if (p === "invalid" || p === "unknown") {
    out.push(`${t} ${p}`);
    continue;
  }
  if (!touched.includes(p)) touched.push(p);
  try {
    if (f[1] === "scan") {
      status.set(p, client.@@pp_scan(«p, f[2], f[3]»));
    } else if (f[1] === "hold") {
      client.@@pp_hold(«p, f[2]»);
      status.set(p, "held");
    } else {
      status.set(p, client.@@pp_release(«p»));
    }
    out.push(`${t} ${status.get(p)}`);
  } catch (e) {
    if (e instanceof parcelpost.Illegal) out.push(`${t} rejected`);
    else if (e instanceof parcelpost.Invalid) out.push(`${t} invalid`);
    else throw e;
  }
}
for (const p of touched) if (!status.has(p)) status.set(p, client.@@pp_parcel_status(«p»));
out.push(`summary ${touched.length}`);
for (const s of ORDER) {
  const n = touched.filter((p) => status.get(p) === s).length;
  if (n) out.push(`  ${s} ${n}`);
}
process.stdout.write(out.map((l) => l + "\n").join(""));
