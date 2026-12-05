"use strict";
const parcelpost = require("./parcelpost");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "")
  .map((l) => l.trim().split(/\s+/));
const client = parcelpost.connect();
const out = [];

function refund(p) {
  try {
    return String(client.@@pp_void_label(«client.@@pp_parcel_label(«p»)»));
  } catch (e) {
    if (e instanceof parcelpost.Conflict) return "in use";
    throw e;
  }
}

function shipReturn(p) {
  let r;
  try {
    r = client.@@pp_create_return(«p»);
  } catch (e) {
    if (e instanceof parcelpost.Conflict) return "not returnable";
    throw e;
  }
  const [carrier, service] = client.@@pp_label_carrier(«client.@@pp_parcel_label(«p»)»);
  let label;
  try {
    label = client.@@pp_buy_label(«client.@@pp_get_quote(«r, carrier, service»)»);
  } catch (e) {
    const why = { unavailable: "carrier down", not_found: "no service", insufficient: "insufficient funds" };
    if (!(e instanceof parcelpost.LibError) || !(e.code in why)) throw e;
    client.@@pp_cancel_parcel(«r»);
    return `failed ${why[e.code]}`;
  }
  return `${r} ${client.@@pp_label_tracking(«label»)} ${client.@@pp_label_price(«label»)}`;
}

function statement(account) {
  const head = `statement ${account}`;
  let n;
  try {
    n = client.@@pp_ledger_size(«account»);
  } catch (e) {
    if (e instanceof parcelpost.Invalid) return [`${head} invalid`];
    if (e instanceof parcelpost.NotFound) return [`${head} unknown`];
    throw e;
  }
  const entries = n ? client.@@pp_ledger(«account, Math.max(0, n - 5), 5») : [];
  return [`${head} ${client.@@pp_balance(«account»)}`, ...entries.map(([a, m]) => `  ${a} ${m}`)];
}

for (const f of lines) {
  if (f[0] === "statement") {
    out.push(...statement(f[1]));
    continue;
  }
  const head = `${f[0]} ${f[1]}`;
  let p;
  try {
    p = client.@@pp_find_tracking(«f[1]»);
  } catch (e) {
    if (e instanceof parcelpost.Invalid) out.push(`${head} invalid`);
    else if (e instanceof parcelpost.NotFound) out.push(`${head} unknown`);
    else throw e;
    continue;
  }
  out.push(`${head} ${f[0] === "refund" ? refund(p) : shipReturn(p)}`);
}
process.stdout.write(out.map((l) => l + "\n").join(""));
