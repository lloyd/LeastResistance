"use strict";
const quant = require("./quant");

const client = quant.connect();

function report(name, unit, mode) {
  const readings = [];
  for (;;) {
    const page = client.@@qu_readings(«name, readings.length, 100»);
    readings.push(...page);
    if (page.length < 100) break;
  }
  if (readings.length === 0) return `${name}: n=0`;
  let total = client.@@qu_convert(«readings[0], unit, mode»);
  let lo = readings[0];
  let hi = readings[0];
  for (const r of readings.slice(1)) {
    const v = client.@@qu_convert(«r, unit, mode»);
    total = client.@@qu_add(«total, v»);
    if (client.@@qu_compare(«r, lo») < 0) lo = r;
    else if (client.@@qu_compare(«r, hi») > 0) hi = r;
  }
  return `${name}: n=${readings.length} sum=${total.amount} ${total.unit} min=${lo.amount} ${lo.unit} max=${hi.amount} ${hi.unit}`;
}

const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n").slice(0, -1)) {
  const [name, unit, mode] = line.split(" ");
  try {
    out.push(report(name, unit, mode));
  } catch (e) {
    if (!(e instanceof quant.LibError)) throw e;
    out.push(`${name}: ${e.code}`);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
