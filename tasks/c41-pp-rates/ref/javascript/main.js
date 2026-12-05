"use strict";
const parcelpost = require("./parcelpost");

const lines = require("fs").readFileSync(0, "utf8").split("\n").map((l) => l.trim()).filter((l) => l !== "");
const client = parcelpost.connect();
const out = [];

const offers = [];
for (const carrier of client.@@pp_list_carriers()) {
  if (client.@@pp_carrier_up(«carrier»)) {
    for (const service of client.@@pp_list_services(«carrier»)) offers.push([carrier, service]);
  }
}

const byteOrder = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

for (const p of lines) {
  let status;
  try {
    status = client.@@pp_parcel_status(«p»);
  } catch (e) {
    if (e instanceof parcelpost.Invalid) out.push(`${p} invalid`);
    else if (e instanceof parcelpost.NotFound) out.push(`${p} unknown`);
    else throw e;
    continue;
  }
  if (status !== "created") {
    out.push(`${p} ${status}`);
    continue;
  }
  const quotes = [];
  let routed = true;
  for (const [carrier, service] of offers) {
    let q;
    try {
      q = client.@@pp_get_quote(«p, carrier, service»);
    } catch (e) {
      if (e instanceof parcelpost.NotFound) continue;
      if (e instanceof parcelpost.Conflict) {
        routed = false;
        break;
      }
      throw e;
    }
    quotes.push([client.@@pp_quote_price(«q»), carrier, service]);
  }
  if (!routed) {
    out.push(`${p} no route`);
    continue;
  }
  quotes.sort((a, b) => a[0] - b[0] || byteOrder(a[1], b[1]) || byteOrder(a[2], b[2]));
  out.push(`${p} ${quotes.length} quotes`);
  for (const [price, carrier, service] of quotes) out.push(`  ${carrier} ${service} ${price}`);
}
process.stdout.write(out.map((l) => l + "\n").join(""));
