"use strict";
const parcelpost = require("./parcelpost");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "")
  .map((l) => l.trim().split(/\s+/));
const client = parcelpost.connect();

// Calls fn() again after up to two retryable failures; the third is thrown.
function retry(fn) {
  for (let attempt = 0; ; attempt++) {
    try {
      return fn();
    } catch (e) {
      if (!(e instanceof parcelpost.Retryable) || attempt === 2) throw e;
    }
  }
}

function buy(p, carrier, service) {
  let q = client.@@pp_get_quote(«p, carrier, service»);
  let failures = 0;
  for (;;) {
    try {
      return client.@@pp_buy_label(«q»);
    } catch (e) {
      if (e instanceof parcelpost.Retryable) {
        failures += 1;
        if (failures === 3) throw e;
      } else if (e instanceof parcelpost.Expired) {
        q = client.@@pp_get_quote(«p, carrier, service»);
      } else {
        throw e;
      }
    }
  }
}

function shipment(n, account, origin, day, items) {
  const parcels = [];
  const labels = [];
  for (let k = 0; k < items.length; k++) {
    const [to, weight, length, width, height, carrier, service] = items[k];
    try {
      const p = client.@@pp_create_parcel(«account, Number(weight), Number(length), Number(width), Number(height)»);
      parcels.push(p);
      client.@@pp_set_route(«p, origin, to»);
      labels.push(buy(p, carrier, service));
    } catch (e) {
      if (!(e instanceof parcelpost.LibError)) throw e;
      const out = [`shipment ${n} failed at parcel ${k + 1}: ${e.code}`];
      const stuck = new Set();
      labels.forEach((label, i) => {
        try {
          retry(() => client.@@pp_void_label(«label»));
        } catch (err) {
          if (!(err instanceof parcelpost.Retryable)) throw err;
          out.push(`  stuck ${label}`);
          stuck.add(parcels[i]);
        }
      });
      for (const p of parcels) if (!stuck.has(p)) client.@@pp_cancel_parcel(«p»);
      return out;
    }
  }
  let head;
  let pickup;
  try {
    pickup = client.@@pp_create_pickup(«account, origin, Number(day)»);
  } catch (e) {
    if (!(e instanceof parcelpost.LibError)) throw e;
    head = `shipment ${n} not picked up: ${e.code}`;
  }
  if (pickup !== undefined) {
    for (const p of parcels) client.@@pp_pickup_add(«pickup, p»);
    try {
      const accepted = retry(() => client.@@pp_complete_pickup(«pickup»));
      head = `shipment ${n} picked up ${pickup} ${accepted}`;
    } catch (e) {
      if (!(e instanceof parcelpost.Retryable)) throw e;
      client.@@pp_cancel_pickup(«pickup»);
      head = `shipment ${n} not picked up: retryable`;
    }
  }
  const out = [head];
  parcels.forEach((p, i) => {
    out.push(`  ${p} ${client.@@pp_label_tracking(«labels[i]»)} ${client.@@pp_label_price(«labels[i]»)}`);
  });
  return out;
}

const out = [];
for (let i = 0, n = 0; i < lines.length;) {
  const head = lines[i++];
  const items = [];
  while (lines[i][0] !== "end") items.push(lines[i++]);
  i++;
  n++;
  out.push(...shipment(n, head[1], head[2], head[3], items));
}
process.stdout.write(out.map((l) => l + "\n").join(""));
