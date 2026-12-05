"use strict";
const quant = require("./quant");

const lines = require("fs").readFileSync(0, "utf8").split("\n").slice(0, -1);
const client = quant.connect();
const dimOf = new Map();
const factor = new Map();
const ranked = new Map();
const byName = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
// Factors are at most 10000 over 10000, so the cross products stay exact in a double.
const biggerFirst = (a, b) => {
  const [an, ad] = factor.get(a);
  const [bn, bd] = factor.get(b);
  return bn * ad - an * bd || byName(a, b);
};
const out = [];

for (const line of lines) {
  let q;
  try {
    q = client.@@qu_parse(«line»);
  } catch (e) {
    if (e instanceof quant.Invalid) out.push("invalid");
    else if (e instanceof quant.NotFound) out.push("unknown");
    else throw e;
    continue;
  }
  if (!dimOf.has(q.unit)) dimOf.set(q.unit, client.@@qu_dimension_of(«q.unit»));
  const d = dimOf.get(q.unit);
  if (!ranked.has(d)) {
    const names = client.@@qu_units(«d»);
    for (const n of names) if (!factor.has(n)) factor.set(n, client.@@qu_factor(«n»));
    ranked.set(d, [...names].sort(biggerFirst));
  }
  for (const cand of ranked.get(d)) {
    try {
      const r = client.@@qu_convert(«q, cand, "exact"»);
      out.push(`${r.amount} ${r.unit}`);
      break;
    } catch (e) {
      if (!(e instanceof quant.Inexact)) throw e;
    }
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
