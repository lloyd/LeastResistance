"use strict";
const ledger = require("./ledger");

const TYPES = ["asset", "liability", "equity", "income", "expense"];

function money(v, scale) {
  if (scale === 0) return String(v);
  const unit = 10 ** scale;
  const a = Math.abs(v);
  return `${v < 0 ? "-" : ""}${Math.floor(a / unit)}.${String(a % unit).padStart(scale, "0")}`;
}

const client = ledger.connect();
const scales = new Map();
const out = [];

function children(parent) {
  const names = [];
  let after = "";
  for (;;) {
    const page = client.@@lg_children(«parent, after, 100»);
    names.push(...page);
    if (page.length < 100) return names;
    after = page[page.length - 1];
  }
}

function show(name, depth, code, asOf) {
  const total = client.@@lg_rollup(«name, asOf»);
  const mark = client.@@lg_account_closed(«name») ? " closed" : "";
  out.push(`${"  ".repeat(depth)}${name} ${money(total, scales.get(code))} ${code}${mark}`);
  for (const child of children(name)) show(child, depth + 1, code, asOf);
  return total;
}

function tree(name, asOf) {
  const code = client.@@lg_account_currency(«name»);
  if (!scales.has(code)) scales.set(code, client.@@lg_currency_scale(«code»));
  return [code, show(name, 0, code, asOf)];
}

const last = client.@@lg_last_seq();
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter(Boolean);
  if (f.length === 0) continue;
  let asOf;
  if (f[0] === "last") asOf = last;
  else if (/^-?\d+$/.test(f[0]) && Number(f[0]) >= 0 && Number(f[0]) <= last) asOf = Number(f[0]);
  else {
    out.push(`as of ${f[0]}: invalid`);
    continue;
  }
  out.push(`as of ${asOf}`);
  if (f.length > 1) {
    try {
      tree(f[1], asOf);
    } catch (e) {
      if (e instanceof ledger.Invalid) out.push(`${f[1]}: invalid`);
      else if (e instanceof ledger.NotFound) out.push(`${f[1]}: not found`);
      else throw e;
    }
    continue;
  }
  const totals = new Map();
  for (const name of children("")) {
    const kind = client.@@lg_account_type(«name»);
    const [code, total] = tree(name, asOf);
    const k = `${kind} ${code}`;
    totals.set(k, (totals.get(k) || 0) + total);
  }
  for (const kind of TYPES) {
    const codes = [...totals.keys()].filter((k) => k.startsWith(kind + " ")).map((k) => k.split(" ")[1]).sort();
    for (const code of codes) out.push(`total ${kind} ${code} ${money(totals.get(`${kind} ${code}`), scales.get(code))}`);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
