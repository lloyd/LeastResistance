"use strict";
const ledger = require("./ledger");
const parcelpost = require("./parcelpost");

const TRIES = 3;
const POSTAGE = "postage";

// Buys a label for the parcel, or throws the failure that ends trying.
function buy(post, parcel, carrier, service) {
  let quote = post.@@pp_get_quote(«parcel, carrier, service»);
  let failed = 0;
  for (;;) {
    try {
      return post.@@pp_buy_label(«quote»);
    } catch (e) {
      if (e instanceof parcelpost.Retryable) {
        failed++;
        if (failed === TRIES) throw e;
      } else if (e instanceof parcelpost.Expired) {
        quote = post.@@pp_get_quote(«parcel, carrier, service»);
      } else {
        throw e;
      }
    }
  }
}

// The entry's sequence number, or null if no post committed.
function charge(books, draft, key, date) {
  for (let n = 0; n < TRIES; n++) {
    try {
      return books.@@lg_post(«draft, key, date»);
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
  return null;
}

function voidLabel(post, label) {
  for (;;) {
    try {
      return post.@@pp_void_label(«label»);
    } catch (e) {
      if (!(e instanceof parcelpost.Retryable)) throw e;
    }
  }
}

class Shipper {
  constructor(account, date) {
    this.post = parcelpost.connect();
    this.books = ledger.connect();
    this.account = account;
    this.date = date;
    this.shipped = 0;
    this.cost = 0;
  }

  order(oid, src, dst, dims, carrier, service) {
    const { post, books } = this;
    const key = `ship:${oid}`;
    try {
      return `booked ${books.@@lg_entry_by_key(«key»)}`;
    } catch (e) {
      if (!(e instanceof ledger.LibError)) throw e;
      if (e.code !== "not_found") return e.code;
    }
    const [weight, length, width, height] = dims;
    let parcel;
    try {
      parcel = post.@@pp_create_parcel(«this.account, weight, length, width, height»);
    } catch (e) {
      if (!(e instanceof parcelpost.LibError)) throw e;
      return e.code;
    }
    let label;
    try {
      post.@@pp_set_route(«parcel, src, dst»);
      label = buy(post, parcel, carrier, service);
    } catch (e) {
      if (!(e instanceof parcelpost.LibError)) throw e;
      post.@@pp_cancel_parcel(«parcel»);
      return e.code;
    }
    const price = post.@@pp_label_price(«label»);
    const draft = books.@@lg_new_draft(«"ship"»);
    let seq = null;
    let why = "retryable";
    try {
      books.@@lg_draft_add(«draft, `shipping:${carrier}`, price»);
      books.@@lg_draft_add(«draft, POSTAGE, -price»);
      seq = charge(books, draft, key, this.date);
    } catch (e) {
      if (!(e instanceof ledger.LibError)) throw e;
      why = e.code;
    }
    if (seq === null) {
      books.@@lg_draft_discard(«draft»);
      voidLabel(post, label);
      post.@@pp_cancel_parcel(«parcel»);
      return `voided ${why}`;
    }
    this.shipped++;
    this.cost += price;
    return `shipped ${parcel} ${label} ${price} as ${seq}`;
  }

  balance() {
    try {
      return this.post.@@pp_balance(«this.account»);
    } catch (e) {
      if (!(e instanceof parcelpost.LibError)) throw e;
      return e.code;
    }
  }
}

function main() {
  const lines = require("fs")
    .readFileSync(0, "utf8")
    .split("\n")
    .map((l) => l.trim().split(/\s+/))
    .filter((f) => f[0] !== "");
  const s = new Shipper(lines[0][1], Number(lines[1][1]));
  const out = [];
  for (const f of lines.slice(2)) {
    const dims = f.slice(4, 8).map(Number);
    out.push(`${f[1]}: ${s.order(f[1], f[2], f[3], dims, f[8], f[9])}`);
  }
  out.push(`shipped ${s.shipped} cost ${s.cost} balance ${s.balance()}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
