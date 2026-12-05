"use strict";
const ledger = require("./ledger");

// Minor units, or null if the amount has more decimals than the scale.
function parseAmount(text, scale) {
  const [whole, frac = ""] = text.split(".");
  if (frac.length > scale) return null;
  return Number(whole) * 10 ** scale + Number(frac.padEnd(scale, "0") || "0");
}

function money(v, scale) {
  if (scale === 0) return String(v);
  const unit = 10 ** scale;
  const a = Math.abs(v);
  return `${v < 0 ? "-" : ""}${Math.floor(a / unit)}.${String(a % unit).padStart(scale, "0")}`;
}

const client = ledger.connect();
const currency = new Map();
const scales = new Map();
const trading = new Set();

function codeOf(account) {
  if (!currency.has(account)) currency.set(account, client.@@lg_account_currency(«account»));
  const code = currency.get(account);
  if (!scales.has(code)) scales.set(code, client.@@lg_currency_scale(«code»));
  return code;
}

function tradingAccount(code) {
  const name = `fx_${code.toLowerCase()}`;
  if (!trading.has(name)) {
    if (!client.@@lg_account_exists(«name»)) client.@@lg_open_account(«name, "equity", code»);
    trading.add(name);
  }
  return name;
}

function transfer(key, day, src, dst, text) {
  try {
    return [`exists ${client.@@lg_entry_by_key(«key»)}`, "skipped"];
  } catch (e) {
    if (!(e instanceof ledger.NotFound)) throw e;
  }
  const a = codeOf(src);
  const b = codeOf(dst);
  const amount = parseAmount(text, scales.get(a));
  if (!amount) return ["bad amount", "failed"];
  let got = amount;
  if (a !== b) {
    got = client.@@lg_convert(«a, b, amount»);
    if (got === 0) return ["too small", "failed"];
  }
  const lines = [[src, -amount], [dst, got]];
  if (a !== b) lines.splice(1, 0, [tradingAccount(a), amount], [tradingAccount(b), -got]);
  const draft = client.@@lg_new_draft(«"transfer"»);
  let seq;
  try {
    for (const [account, v] of lines) client.@@lg_draft_add(«draft, account, v»);
    seq = client.@@lg_post(«draft, key, Number(day.replaceAll("-", ""))»);
  } catch (e) {
    client.@@lg_draft_discard(«draft»);
    throw e;
  }
  return [`posted ${seq} ${money(amount, scales.get(a))} ${a} -> ${money(got, scales.get(b))} ${b}`, "posted"];
}

const out = [];
const counts = { posted: 0, failed: 0, skipped: 0 };
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f.length < 5) continue;
  let msg;
  let what;
  try {
    [msg, what] = transfer(...f);
  } catch (e) {
    if (!(e instanceof ledger.LibError)) throw e;
    [msg, what] = [e.code, "failed"];
  }
  out.push(`${f[0]}: ${msg}`);
  counts[what]++;
}
out.push(`posted ${counts.posted} failed ${counts.failed} skipped ${counts.skipped}`);
process.stdout.write(out.map((x) => x + "\n").join(""));
