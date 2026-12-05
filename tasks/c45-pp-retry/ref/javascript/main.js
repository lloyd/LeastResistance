"use strict";
const parcelpost = require("./parcelpost");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "")
  .map((l) => l.trim().split(/\s+/));
const client = parcelpost.connect();

function buy(p, service, carriers) {
  for (const carrier of carriers) {
    let q;
    try {
      q = client.@@pp_get_quote(«p, carrier, service»);
    } catch (e) {
      if (e instanceof parcelpost.Unavailable || e instanceof parcelpost.NotFound || e instanceof parcelpost.Invalid) {
        continue;
      }
      if (e instanceof parcelpost.Conflict) return "not ready";
      throw e;
    }
    let failures = 0;
    while (failures < 3) {
      let label;
      try {
        label = client.@@pp_buy_label(«q»);
      } catch (e) {
        if (e instanceof parcelpost.Retryable) failures += 1;
        else if (e instanceof parcelpost.Expired) q = client.@@pp_get_quote(«p, carrier, service»);
        else if (e instanceof parcelpost.Insufficient) return "insufficient funds";
        else throw e;
        continue;
      }
      return `${client.@@pp_label_tracking(«label»)} ${client.@@pp_label_price(«label»)}`;
    }
  }
  return "failed";
}

const out = lines.map((f) => `${f[0]} ${buy(f[0], f[1], f.slice(2))}`);
process.stdout.write(out.map((l) => l + "\n").join(""));
