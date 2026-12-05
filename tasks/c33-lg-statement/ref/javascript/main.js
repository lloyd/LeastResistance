"use strict";
const ledger = require("./ledger");

function money(v, scale) {
  if (scale === 0) return String(v);
  const unit = 10 ** scale;
  const a = Math.abs(v);
  const frac = String(a % unit).padStart(scale, "0");
  return `${v < 0 ? "-" : ""}${Math.floor(a / unit)}.${frac}`;
}

const pad = (n, w) => String(n).padStart(w, "0");

const names = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean);
const client = ledger.connect();
const scales = new Map();
const dates = new Map();
const out = [];

for (const name of names) {
  let code;
  try {
    code = client.@@lg_account_currency(«name»);
  } catch (e) {
    if (e instanceof ledger.Invalid) out.push(`${name}: invalid`);
    else if (e instanceof ledger.NotFound) out.push(`${name}: not found`);
    else throw e;
    continue;
  }
  if (!scales.has(code)) scales.set(code, client.@@lg_currency_scale(«code»));
  const scale = scales.get(code);
  out.push(`${name} ${code}`);
  let after = 0;
  let total = 0;
  let n = 0;
  for (;;) {
    const page = client.@@lg_register(«name, after, 100»);
    for (const [seq, amount] of page) {
      if (!dates.has(seq)) {
        const d = client.@@lg_entry_date(«seq»);
        dates.set(seq, `${pad(Math.floor(d / 10000), 4)}-${pad(Math.floor(d / 100) % 100, 2)}-${pad(d % 100, 2)}`);
      }
      total += amount;
      n++;
      out.push(`${seq} ${dates.get(seq)} ${money(amount, scale)} ${money(total, scale)}`);
    }
    if (page.length < 100) break;
    after = page[page.length - 1][0];
  }
  out.push(`lines ${n} balance ${money(total, scale)}`);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
