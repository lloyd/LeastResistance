"use strict";
const quant = require("./quant");

const client = quant.connect();

// Runs one batch; returns null, or the failing move's number and kind after rolling the batch back.
function apply(line) {
  const done = [];
  const moves = line.split("; ");
  for (let k = 0; k < moves.length; k++) {
    const [src, dst, amount, unit] = moves[k].split(" ");
    const q = new quant.Quantity(Number(amount), unit);
    try {
      client.@@qu_withdraw(«src, q»);
      done.push(["withdrew", src, q]);
      client.@@qu_deposit(«dst, q»);
      done.push(["deposited", dst, q]);
    } catch (e) {
      if (!(e instanceof quant.LibError)) throw e;
      for (const [step, reg, dq] of done.reverse()) {
        if (step === "withdrew") client.@@qu_deposit(«reg, dq»);
        else client.@@qu_withdraw(«reg, dq»);
      }
      return [k + 1, e.code];
    }
  }
  return null;
}

const out = [];
const lines = require("fs").readFileSync(0, "utf8").split("\n").slice(0, -1);
lines.forEach((line, i) => {
  const failed = apply(line);
  out.push(failed === null ? `batch ${i + 1} ok` : `batch ${i + 1} failed at move ${failed[0]}: ${failed[1]}`);
});
let after = "";
for (;;) {
  const page = client.@@qu_registers(«"", after, 100»);
  for (const reg of page) {
    const q = client.@@qu_load(«reg»);
    out.push(`${reg} = ${q.amount} ${q.unit}`);
  }
  if (page.length < 100) break;
  after = page[page.length - 1];
}
process.stdout.write(out.map((x) => x + "\n").join(""));
