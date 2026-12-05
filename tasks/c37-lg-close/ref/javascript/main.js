"use strict";
const ledger = require("./ledger");

const RETAINED = "equity:retained";

function money(v, scale) {
  if (scale === 0) return String(v);
  const unit = 10 ** scale;
  const a = Math.abs(v);
  return `${v < 0 ? "-" : ""}${Math.floor(a / unit)}.${String(a % unit).padStart(scale, "0")}`;
}

function lastDay(period) {
  const y = Math.floor(period / 100);
  const m = period % 100;
  if (m === 2) return y % 4 === 0 && (y % 100 !== 0 || y % 400 === 0) ? 29 : 28;
  return [4, 6, 9, 11].includes(m) ? 30 : 31;
}

class Closer {
  constructor(client, code, scale) {
    this.client = client;
    this.code = code;
    this.scale = scale;
    this.kinds = new Map();
    this.currency = new Map();
  }

  // Whether the account's lines go into the closing entry.
  counts(account) {
    const c = this.client;
    if (!this.kinds.has(account)) this.kinds.set(account, c.@@lg_account_type(«account»));
    const kind = this.kinds.get(account);
    if (kind !== "income" && kind !== "expense") return false;
    if (!this.currency.has(account)) this.currency.set(account, c.@@lg_account_currency(«account»));
    return this.currency.get(account) === this.code;
  }

  sums(period) {
    const c = this.client;
    const net = new Map();
    let after = 0;
    for (;;) {
      const page = c.@@lg_entries_dated(«period * 100 + 1, period * 100 + 31, after, 100»);
      for (const seq of page) {
        for (const [account, v] of c.@@lg_entry_lines(«seq»)) {
          if (this.counts(account)) net.set(account, (net.get(account) || 0) + v);
        }
      }
      if (page.length < 100) return [...net].filter(([, v]) => v !== 0);
      after = page[page.length - 1];
    }
  }

  close(period) {
    const c = this.client;
    if (c.@@lg_period_closed(«period»)) return "already closed";
    const key = `close:${period}`;
    let msg;
    try {
      msg = `entry ${c.@@lg_entry_by_key(«key»)} exists`;
    } catch (e) {
      if (e.code !== "not_found") throw e;
      msg = this.post(period, key);
    }
    c.@@lg_close_period(«period»);
    return msg;
  }

  post(period, key) {
    const c = this.client;
    const net = this.sums(period);
    if (net.length === 0) return "no entry";
    // Names are plain ASCII, so code unit order is the library's byte order.
    net.sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0));
    const total = net.reduce((s, [, v]) => s + v, 0);
    const draft = c.@@lg_new_draft(«"closing"»);
    let seq;
    try {
      for (const [account, v] of net) c.@@lg_draft_add(«draft, account, -v»);
      if (total !== 0) c.@@lg_draft_add(«draft, RETAINED, total»);
      seq = c.@@lg_post(«draft, key, period * 100 + lastDay(period)»);
    } catch (e) {
      c.@@lg_draft_discard(«draft»);
      throw e;
    }
    return `entry ${seq} profit ${money(-total, this.scale)} ${this.code}`;
  }
}

function main() {
  const c = ledger.connect();
  const out = [];
  let code;
  let scale;
  try {
    code = c.@@lg_account_currency(«RETAINED»);
    scale = c.@@lg_currency_scale(«code»);
  } catch (e) {
    if (!e.code) throw e;
    process.stdout.write(`${RETAINED}: ${e.code}\n`);
    return;
  }
  const closer = new Closer(c, code, scale);
  const input = require("fs").readFileSync(0, "utf8");
  for (const text of input.split(/\s+/).filter(Boolean)) {
    try {
      out.push(`${text}: ${closer.close(Number(text))}`);
    } catch (e) {
      if (!e.code) throw e;
      out.push(`${text}: ${e.code}`);
    }
  }
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
