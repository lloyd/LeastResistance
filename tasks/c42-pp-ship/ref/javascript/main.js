"use strict";
const parcelpost = require("./parcelpost");

const WHY = { bad_address: "bad route", unavailable: "carrier down", insufficient: "insufficient funds" };

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "")
  .map((l) => l.trim().split(/\s+/));
const account = lines[0][1];
const client = parcelpost.connect();
const out = [];

function order(keys, f) {
  if (!keys.has(f[0]) || !keys.has(f[1])) return "unknown address";
  const [weight, length, width, height] = f.slice(2, 6).map(Number);
  const [carrier, service] = [f[6], f[7]];
  let p;
  try {
    p = client.@@pp_create_parcel(«account, weight, length, width, height»);
  } catch (e) {
    if (e instanceof parcelpost.Invalid) return "invalid parcel";
    throw e;
  }
  let label;
  try {
    client.@@pp_set_route(«p, keys.get(f[0]), keys.get(f[1])»);
    const q = client.@@pp_get_quote(«p, carrier, service»);
    label = client.@@pp_buy_label(«q»);
  } catch (e) {
    if (!(e instanceof parcelpost.LibError)) throw e;
    client.@@pp_cancel_parcel(«p»);
    return WHY[e.code] || "no service";
  }
  return `${p} ${client.@@pp_label_tracking(«label»)} ${client.@@pp_label_price(«label»)}`;
}

function run() {
  try {
    if (client.@@pp_account_status(«account») === "closed") {
      out.push(`${account} closed`);
      return;
    }
  } catch (e) {
    if (!(e instanceof parcelpost.NotFound)) throw e;
    client.@@pp_open_account(«account»);
    out.push(`opened ${account}`);
  }
  const keys = new Map();
  let orders = 0;
  for (const f of lines.slice(1)) {
    if (f[0] === "deposit") {
      try {
        out.push(`balance ${client.@@pp_deposit(«account, Number(f[1])»)}`);
      } catch (e) {
        if (!(e instanceof parcelpost.Invalid)) throw e;
        out.push("invalid amount");
      }
    } else if (f[0] === "address") {
      keys.delete(f[1]);
      try {
        keys.set(f[1], client.@@pp_add_address(«account, f[2], f[3], f[4]»));
        out.push(`${f[1]} ${keys.get(f[1])}`);
      } catch (e) {
        if (!(e instanceof parcelpost.BadAddress)) throw e;
        out.push(`${f[1]} bad address`);
      }
    } else if (f[0] === "order") {
      orders += 1;
      out.push(`order ${orders}: ${order(keys, f.slice(1))}`);
    }
  }
  out.push(`balance ${client.@@pp_balance(«account»)}`);
}

run();
process.stdout.write(out.map((l) => l + "\n").join(""));
