"use strict";
const ledger = require("./ledger");

// Minor units, or null if the amount has more decimals than the scale.
function parseAmount(text, scale) {
  const neg = text.startsWith("-");
  const [whole, frac = ""] = text.replace(/^-/, "").split(".");
  if (frac.length > scale) return null;
  const v = Number(whole) * 10 ** scale + Number(frac.padEnd(scale, "0") || "0");
  return neg ? -v : v;
}

const blocks = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter(Boolean);
  if (f.length === 0) continue;
  if (f[0] === "txn") blocks.push({ key: f[1], day: f[2], memo: f[3], lines: [] });
  else if (f[0] !== "end") blocks[blocks.length - 1].lines.push([f[0], f[1]]);
}

const client = ledger.connect();
const currency = new Map();
const scales = new Map();
const out = [];
const counts = { posted: 0, failed: 0, skipped: 0 };
const report = (key, text, what) => {
  out.push(`${key}: ${text}`);
  counts[what]++;
};

for (const { key, day, memo, lines } of blocks) {
  try {
    report(key, `exists ${client.@@lg_entry_by_key(«key»)}`, "skipped");
    continue;
  } catch (e) {
    if (!(e instanceof ledger.LibError)) throw e;
    if (!(e instanceof ledger.NotFound)) {
      report(key, e.code, "failed");
      continue;
    }
  }
  const amounts = [];
  let failure = null;
  for (const [account, text] of lines) {
    try {
      if (!currency.has(account)) currency.set(account, client.@@lg_account_currency(«account»));
      const code = currency.get(account);
      if (!scales.has(code)) scales.set(code, client.@@lg_currency_scale(«code»));
      const amount = parseAmount(text, scales.get(code));
      if (amount === null) failure = "bad amount";
      else amounts.push(amount);
    } catch (e) {
      if (!(e instanceof ledger.LibError)) throw e;
      failure = e.code;
    }
    if (failure) break;
  }
  if (failure) {
    report(key, failure, "failed");
    continue;
  }
  let draft;
  try {
    draft = client.@@lg_new_draft(«memo»);
  } catch (e) {
    if (!(e instanceof ledger.LibError)) throw e;
    report(key, e.code, "failed");
    continue;
  }
  try {
    lines.forEach(([account], i) => client.@@lg_draft_add(«draft, account, amounts[i]»));
    const seq = client.@@lg_post(«draft, key, Number(day.replaceAll("-", ""))»);
    report(key, `posted ${seq}`, "posted");
  } catch (e) {
    if (!(e instanceof ledger.LibError)) throw e;
    client.@@lg_draft_discard(«draft»);
    report(key, e.code, "failed");
  }
}
out.push(`posted ${counts.posted} failed ${counts.failed} skipped ${counts.skipped}`);
process.stdout.write(out.map((x) => x + "\n").join(""));
