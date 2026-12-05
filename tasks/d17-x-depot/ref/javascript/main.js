"use strict";
const gridline = require("./gridline");
const ledger = require("./ledger");
const parcelpost = require("./parcelpost");
const quant = require("./quant");

const TRIES = 3;

// A failure that ends an order, with what to print.
class Stop extends Error {
  constructor(why) {
    super(why);
    this.why = why;
  }
}

function kindOf(e, lib) {
  if (!(e instanceof lib.LibError)) throw e;
  return e.code;
}

class Depot {
  constructor(cfg) {
    this.grid = gridline.connect();
    this.units = quant.connect();
    this.post = parcelpost.connect();
    this.books = ledger.connect();
    this.account = cfg.account[0];
    this.dock = cfg.dock[0];
    this.map = cfg.map[0];
    this.value = cfg.value[0];
    this.date = Number(cfg.date[0]);
    this.items = new Map();
    this.shipped = 0;
    this.cost = 0;
    this.postage = 0;
  }

  // Reads the map once: the bins of every SKU, in row-major order, leaving
  // out locked cells.
  setup() {
    const { grid } = this;
    const area = grid.@@gl_extent(«this.map»);
    const skus = grid.@@gl_read_rect(«this.map, "sku", area»);
    const stock = grid.@@gl_read_rect(«this.map, "stock", area»);
    const locks = grid.@@gl_locks(«this.map»).map(([, r]) => r);
    this.bins = new Map();
    for (let y = 0; y < area.h; y++) {
      for (let x = 0; x < area.w; x++) {
        const i = y * area.w + x;
        if (skus[i] === 0 || locks.some((r) => r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h)) continue;
        if (!this.bins.has(skus[i])) this.bins.set(skus[i], []);
        this.bins.get(skus[i]).push({ x, y, stock: stock[i] });
      }
    }
  }

  // The SKU's unit mass and unit cost, loaded once per run, or the kind of
  // the failure.
  item(sku) {
    if (!this.items.has(sku)) {
      try {
        const mass = this.units.@@qu_load(«`mass_${sku}`»);
        const cost = this.units.@@qu_load(«`cost_${sku}`»);
        this.items.set(sku, [mass, cost]);
      } catch (e) {
        this.items.set(sku, kindOf(e, quant));
      }
    }
    return this.items.get(sku);
  }

  // Shifts a bin's stock, trying again while busy, up to tries attempts
  // (Infinity for no limit).
  shift(bin, delta, tries) {
    for (let n = 1; ; n++) {
      try {
        this.grid.@@gl_shift(«this.map, "stock", new gridline.Rect(bin.x, bin.y, 1, 1), delta»);
        bin.stock += delta;
        return;
      } catch (e) {
        if (!(e instanceof gridline.Busy) || n === tries) throw e;
      }
    }
  }

  putBack(taken) {
    for (const [bin, n] of taken) this.shift(bin, n, Infinity);
  }

  // Takes qty units from the SKU's bins: the bins and amounts taken.
  take(sku, qty) {
    const plan = [];
    let left = qty;
    for (const bin of this.bins.get(sku) || []) {
      if (left === 0) break;
      if (bin.stock > 0) {
        const n = Math.min(bin.stock, left);
        plan.push([bin, n]);
        left -= n;
      }
    }
    if (left > 0) throw new Stop("short");
    const taken = [];
    try {
      for (const [bin, n] of plan) {
        this.shift(bin, -n, TRIES);
        taken.push([bin, n]);
      }
    } catch (e) {
      const why = kindOf(e, gridline);
      this.putBack(taken);
      throw new Stop(why);
    }
    return taken;
  }

  buy(parcel, carrier, service) {
    const { post } = this;
    let quote = post.@@pp_get_quote(«parcel, carrier, service»);
    let failed = 0;
    for (;;) {
      try {
        return post.@@pp_buy_label(«quote»);
      } catch (e) {
        if (e instanceof parcelpost.Retryable) {
          if (++failed === TRIES) throw e;
        } else if (e instanceof parcelpost.Expired) {
          quote = post.@@pp_get_quote(«parcel, carrier, service»);
        } else {
          throw e;
        }
      }
    }
  }

  voidLabel(label) {
    for (;;) {
      try {
        return this.post.@@pp_void_label(«label»);
      } catch (e) {
        if (!(e instanceof parcelpost.Retryable)) throw e;
      }
    }
  }

  withdraw(amount) {
    const q = new quant.Quantity(amount, "ct");
    for (let n = 1; ; n++) {
      try {
        return this.units.@@qu_withdraw(«this.value, q»);
      } catch (e) {
        if (!(e instanceof quant.Busy) || n === TRIES) throw e;
      }
    }
  }

  refund(amount) {
    const q = new quant.Quantity(amount, "ct");
    for (;;) {
      try {
        return this.units.@@qu_deposit(«this.value, q»);
      } catch (e) {
        if (!(e instanceof quant.Busy)) throw e;
      }
    }
  }

  // The entry's sequence number, or the kind of the failure as a string.
  book(key, carrier, cost, price) {
    const { books } = this;
    const draft = books.@@lg_new_draft(«"ord"»);
    let why = "retryable";
    try {
      const lines = [["cogs", cost], ["inventory", -cost], [`shipping:${carrier}`, price], ["postage", -price]];
      for (const [account, amount] of lines) books.@@lg_draft_add(«draft, account, amount»);
      for (let n = 0; n < TRIES; n++) {
        try {
          return books.@@lg_post(«draft, key, this.date»);
        } catch (e) {
          if (!(e instanceof ledger.Retryable)) throw e;
        }
      }
      // A retryable failure may hide a commit, and only the key can tell.
      try {
        return books.@@lg_entry_by_key(«key»);
      } catch (e) {
        if (!(e instanceof ledger.NotFound)) throw e;
      }
    } catch (e) {
      why = kindOf(e, ledger);
    }
    books.@@lg_draft_discard(«draft»);
    return why;
  }

  order(oid, sku, qty, dst, dims, carrier, service) {
    try {
      return this.fill(oid, sku, qty, dst, dims, carrier, service);
    } catch (e) {
      if (!(e instanceof Stop)) throw e;
      return e.why;
    }
  }

  fill(oid, sku, qty, dst, dims, carrier, service) {
    const { units, post } = this;
    const key = `ord:${oid}`;
    try {
      return `booked ${this.books.@@lg_entry_by_key(«key»)}`;
    } catch (e) {
      const why = kindOf(e, ledger);
      if (why !== "not_found") return why;
    }
    const item = this.item(sku);
    if (typeof item === "string") return item;
    const [mass, unitCost] = item;
    let weight, cost;
    try {
      const totalMass = units.@@qu_scale(«mass, qty, 1, "exact"»);
      weight = units.@@qu_convert(«totalMass, "g", "ceil"»).amount;
      const totalCost = units.@@qu_scale(«unitCost, qty, 1, "exact"»);
      cost = units.@@qu_convert(«totalCost, "ct", "exact"»).amount;
    } catch (e) {
      return kindOf(e, quant);
    }
    const taken = this.take(sku, qty);
    const [length, width, height] = dims;
    let parcel;
    try {
      parcel = post.@@pp_create_parcel(«this.account, weight, length, width, height»);
    } catch (e) {
      this.putBack(taken);
      return kindOf(e, parcelpost);
    }
    let label;
    try {
      post.@@pp_set_route(«parcel, this.dock, dst»);
      label = this.buy(parcel, carrier, service);
    } catch (e) {
      const why = kindOf(e, parcelpost);
      post.@@pp_cancel_parcel(«parcel»);
      this.putBack(taken);
      return why;
    }
    const price = post.@@pp_label_price(«label»);
    let why;
    try {
      this.withdraw(cost);
      const seq = this.book(key, carrier, cost, price);
      if (typeof seq !== "string") {
        this.shipped++;
        this.cost += cost;
        this.postage += price;
        return `shipped ${parcel} ${label} weight ${weight} cost ${cost} price ${price} as ${seq}`;
      }
      this.refund(cost);
      why = `voided ${seq}`;
    } catch (e) {
      why = `unvalued ${kindOf(e, quant)}`;
    }
    this.voidLabel(label);
    post.@@pp_cancel_parcel(«parcel»);
    this.putBack(taken);
    return why;
  }

  summary() {
    let value;
    try {
      const held = this.units.@@qu_load(«this.value»);
      value = this.units.@@qu_format(«held»);
    } catch (e) {
      value = kindOf(e, quant);
    }
    return `shipped ${this.shipped} cost ${this.cost} postage ${this.postage} value ${value}`;
  }
}

function main() {
  const cfg = {};
  const orders = [];
  for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "order") orders.push(f.slice(1));
    else if (f[0] !== "") cfg[f[0]] = f.slice(1);
  }
  const d = new Depot(cfg);
  try {
    d.setup();
  } catch (e) {
    process.stdout.write(`map: ${kindOf(e, gridline)}\n`);
    return;
  }
  const out = [];
  for (const [oid, sku, qty, dst, length, width, height, carrier, service] of orders) {
    const dims = [Number(length), Number(width), Number(height)];
    out.push(`${oid}: ${d.order(oid, Number(sku), Number(qty), dst, dims, carrier, service)}`);
  }
  out.push(d.summary());
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
