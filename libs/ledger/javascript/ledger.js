"use strict";
// ledger: double-entry books in integer minor units. See ledger.md.
const fs = require("fs");

const FIXTURE = "ledger_fixture.txt";
const STATE = "ledger_state.txt";
const CODE = /^[A-Z]{3}$/;
const ACCOUNT = /^[a-z][a-z0-9_]{0,15}(:[a-z][a-z0-9_]{0,15}){0,3}$/;
const KEY = /^[a-z0-9][a-z0-9_.:-]{0,39}$/;
const MEMO = /^[a-z0-9_.:-]{1,32}$/;
const TYPES = ["asset", "liability", "equity", "income", "expense"];
const ACCOUNT_MAX = 48;
const AMOUNT_MAX = 1e9;
const RATE_MAX = 1e6;
const SCALE_MAX = 4;
const CURRENCIES_MAX = 16;
const DRAFTS_MAX = 8;
const LINES_MAX = 20;
const PAGE_MAX = 100;

class LibError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
    this.name = this.constructor.name;
  }
}
class Invalid extends LibError { constructor(m) { super("invalid", m); } }
class NotFound extends LibError { constructor(m) { super("not_found", m); } }
class Conflict extends LibError { constructor(m) { super("conflict", m); } }
class Unbalanced extends LibError { constructor(m) { super("unbalanced", m); } }
class Closed extends LibError { constructor(m) { super("closed", m); } }
class Retryable extends LibError { constructor(m) { super("retryable", m); } }

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const isInt = (v) => Number.isSafeInteger(v);
const isText = (v) => typeof v === "string";

function validDate(d) {
  const y = Math.trunc(d / 10000), m = Math.trunc(d / 100) % 100, day = d % 100;
  return isInt(d) && y >= 1900 && y <= 2999 && m >= 1 && m <= 12 && day >= 1 && day <= 31;
}

function validPeriod(p) {
  const y = Math.trunc(p / 100), m = p % 100;
  return isInt(p) && y >= 1900 && y <= 2999 && m >= 1 && m <= 12;
}

function checkCode(code) {
  if (!isText(code) || !CODE.test(code)) throw new Invalid(`bad currency code ${code}`);
}

function checkAccount(name) {
  if (!isText(name) || name.length > ACCOUNT_MAX || !ACCOUNT.test(name)) throw new Invalid(`bad account name ${name}`);
}

function checkLimit(limit) {
  if (!isInt(limit) || limit < 1 || limit > PAGE_MAX) throw new Invalid(`bad limit ${limit}`);
}

function checkAmount(amount) {
  if (!isInt(amount) || amount < -AMOUNT_MAX || amount > AMOUNT_MAX) throw new Invalid(`bad amount ${amount}`);
}

function checkPostKey(key) {
  if (!isText(key) || (key !== "" && !KEY.test(key))) throw new Invalid(`bad key ${key}`);
}

function checkDate(date) {
  if (!validDate(date)) throw new Invalid(`bad date ${date}`);
}

function checkPeriod(period) {
  if (!validPeriod(period)) throw new Invalid(`bad period ${period}`);
}

function checkSeq(after) {
  if (!isInt(after)) throw new Invalid(`bad sequence number ${after}`);
}

function parentOf(name) {
  const i = name.lastIndexOf(":");
  return i < 0 ? "" : name.slice(0, i);
}

const depthOf = (name) => name.split(":").length - 1;

class Client {
  constructor(text, save) {
    this._currencies = new Map();
    this._rates = new Map();
    this._accounts = new Map();
    this._periods = new Set();
    this._entries = [];
    this._drafts = new Map();
    this._faults = new Map();
    this._attempts = 0;
    this._next = 1;
    this._save = save;
    this._calls = 0;
    this._parse(text);
  }

  _parse(text) {
    // Lines attach to the entry or draft most recently read.
    let lines = null;
    for (const raw of text.split("\n")) {
      const f = raw.split(/\s+/).filter(Boolean);
      if (f.length === 0) continue;
      const n = (i) => Number(f[i]);
      switch (f[0]) {
        case "currency": this._currencies.set(f[1], n(2)); break;
        case "rate": this._rates.set(`${f[1]} ${f[2]}`, [n(3), n(4)]); break;
        case "account": this._accounts.set(f[1], { kind: f[2], currency: f[3], closed: f[4] === "closed" }); break;
        case "period": this._periods.add(n(1)); break;
        case "entry": {
          const e = { seq: n(1), date: n(2), key: f[3] === "-" ? "" : f[3], memo: f[4], reverses: n(5), lines: [] };
          this._entries.push(e);
          lines = e.lines;
          break;
        }
        case "draft": {
          const d = { memo: f[2], lines: [] };
          this._drafts.set(n(1), d);
          lines = d.lines;
          break;
        }
        case "line": if (lines) lines.push([f[1], n(2)]); break;
        case "fault": this._faults.set(n(1), f[2]); break;
        case "attempts": this._attempts = n(1); break;
      }
    }
    for (const id of this._drafts.keys()) this._next = Math.max(this._next, id + 1);
  }

  _dump() {
    let out = "";
    for (const code of [...this._currencies.keys()].sort(cmp)) out += `currency ${code} ${this._currencies.get(code)}\n`;
    for (const k of [...this._rates.keys()].sort(cmp)) {
      const [num, den] = this._rates.get(k);
      out += `rate ${k} ${num} ${den}\n`;
    }
    for (const name of [...this._accounts.keys()].sort(cmp)) {
      const a = this._accounts.get(name);
      out += `account ${name} ${a.kind} ${a.currency} ${a.closed ? "closed" : "open"}\n`;
    }
    for (const p of [...this._periods].sort((a, b) => a - b)) out += `period ${p}\n`;
    for (const e of this._entries) {
      out += `entry ${e.seq} ${e.date} ${e.key || "-"} ${e.memo} ${e.reverses}\n`;
      for (const [a, v] of e.lines) out += `line ${a} ${v}\n`;
    }
    for (const id of [...this._drafts.keys()].sort((a, b) => a - b)) {
      const d = this._drafts.get(id);
      out += `draft ${id} ${d.memo}\n`;
      for (const [a, v] of d.lines) out += `line ${a} ${v}\n`;
    }
    for (const n of [...this._faults.keys()].sort((a, b) => a - b)) out += `fault ${n} ${this._faults.get(n)}\n`;
    return out + `attempts ${this._attempts}\n`;
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  _currency(code) {
    if (!this._currencies.has(code)) throw new NotFound(`no currency ${code}`);
  }

  _account(name) {
    if (!this._accounts.has(name)) throw new NotFound(`no account ${name}`);
    return this._accounts.get(name);
  }

  _draft(id) {
    if (!this._drafts.has(id)) throw new NotFound(`no draft ${id}`);
    return this._drafts.get(id);
  }

  _entry(seq) {
    if (!isInt(seq) || seq < 1 || seq > this._entries.length) throw new NotFound(`no entry ${seq}`);
    return this._entries[seq - 1];
  }

  _byKey(key) {
    if (key === "") return 0;
    const e = this._entries.find((x) => x.key === key);
    return e ? e.seq : 0;
  }

  _checkAsOf(asOf) {
    if (!isInt(asOf) || asOf < 0 || asOf > this._entries.length) throw new Invalid(`bad sequence number ${asOf}`);
  }

  _sum(asOf, match) {
    let total = 0;
    for (const e of this._entries.slice(0, asOf)) {
      for (const [a, v] of e.lines) if (match(a)) total += v;
    }
    return total;
  }

  _anyClosed(lines) {
    for (const [a] of lines) {
      if (this._accounts.get(a).closed) throw new Closed(`account ${a} is closed`);
    }
  }

  _rate(base, quote) {
    checkCode(base);
    checkCode(quote);
    this._currency(base);
    this._currency(quote);
    const r = this._rates.get(`${base} ${quote}`);
    if (!r) throw new NotFound(`no rate ${base} ${quote}`);
    return r;
  }

  // The step every write shares: count the attempt, apply any scripted
  // fault, then append the entry. A lost reply still commits, so a retry
  // with the same key finds the entry.
  _commit(date, key, memo, reverses, lines, draft) {
    this._attempts++;
    const fault = this._faults.get(this._attempts);
    if (fault === "fail") throw new Retryable(`attempt ${this._attempts} failed`);
    const seq = this._entries.length + 1;
    this._entries.push({ seq, date, key, memo, reverses, lines: lines.map(([a, v]) => [a, v]) });
    if (draft !== null) this._drafts.delete(draft);
    if (fault === "lost") throw new Retryable(`attempt ${this._attempts} lost its reply`);
    return seq;
  }

  @@lg_add_currency(«code, scale») {
    return this._run(() => {
      checkCode(code);
      if (!isInt(scale) || scale < 0 || scale > SCALE_MAX) throw new Invalid(`bad scale ${scale}`);
      if (this._currencies.has(code)) throw new Conflict(`currency ${code} exists`);
      if (this._currencies.size >= CURRENCIES_MAX) throw new Conflict("too many currencies");
      this._currencies.set(code, scale);
    });
  }

  @@lg_currency_scale(«code») {
    return this._run(() => {
      checkCode(code);
      this._currency(code);
      return this._currencies.get(code);
    });
  }

  @@lg_currencies() {
    return this._run(() => [...this._currencies.keys()].sort(cmp));
  }

  @@lg_drop_currency(«code») {
    return this._run(() => {
      checkCode(code);
      this._currency(code);
      if ([...this._accounts.values()].some((a) => a.currency === code)) throw new Conflict(`currency ${code} has accounts`);
      if ([...this._rates.keys()].some((k) => k.split(" ").includes(code))) throw new Conflict(`currency ${code} has rates`);
      this._currencies.delete(code);
    });
  }

  @@lg_set_rate(«base, quote, num, den») {
    return this._run(() => {
      checkCode(base);
      checkCode(quote);
      if (base === quote) throw new Invalid("a rate needs two currencies");
      for (const v of [num, den]) {
        if (!isInt(v) || v < 1 || v > RATE_MAX) throw new Invalid(`bad rate term ${v}`);
      }
      this._currency(base);
      this._currency(quote);
      this._rates.set(`${base} ${quote}`, [num, den]);
    });
  }

  @@lg_rate(«base, quote») {
    return this._run(() => [...this._rate(base, quote)]);
  }

  @@lg_drop_rate(«base, quote») {
    return this._run(() => {
      this._rate(base, quote);
      this._rates.delete(`${base} ${quote}`);
    });
  }

  @@lg_convert(«base, quote, amount») {
    return this._run(() => {
      checkCode(base);
      checkCode(quote);
      checkAmount(amount);
      this._currency(base);
      this._currency(quote);
      if (base === quote) return amount;
      const [num, den] = this._rate(base, quote);
      // Amounts and rate terms are bounded so this product stays below 2^53.
      const p = Math.abs(amount) * num;
      let q = Math.floor(p / den);
      const r = p - q * den;
      if (2 * r > den || (2 * r === den && q % 2 === 1)) q++;
      return amount < 0 ? -q : q;
    });
  }

  @@lg_open_account(«name, kind, currency») {
    return this._run(() => {
      checkAccount(name);
      if (!TYPES.includes(kind)) throw new Invalid(`bad account type ${kind}`);
      checkCode(currency);
      this._currency(currency);
      const parent = parentOf(name);
      if (parent) this._account(parent);
      if (this._accounts.has(name)) throw new Conflict(`account ${name} exists`);
      if (parent) {
        const p = this._accounts.get(parent);
        if (p.kind !== kind || p.currency !== currency) throw new Conflict(`account ${name} differs from its parent`);
        if (p.closed) throw new Closed(`account ${parent} is closed`);
      }
      this._accounts.set(name, { kind, currency, closed: false });
    });
  }

  @@lg_account_type(«name») {
    return this._run(() => {
      checkAccount(name);
      return this._account(name).kind;
    });
  }

  @@lg_account_currency(«name») {
    return this._run(() => {
      checkAccount(name);
      return this._account(name).currency;
    });
  }

  @@lg_account_exists(«name») {
    return this._run(() => {
      checkAccount(name);
      return this._accounts.has(name);
    });
  }

  @@lg_account_closed(«name») {
    return this._run(() => {
      checkAccount(name);
      return this._account(name).closed;
    });
  }

  @@lg_close_account(«name») {
    return this._run(() => {
      checkAccount(name);
      const a = this._account(name);
      if (a.closed) throw new Conflict(`account ${name} is already closed`);
      if (this._sum(this._entries.length, (x) => x === name) !== 0) throw new Conflict(`account ${name} has a balance`);
      for (const [k, v] of this._accounts) {
        if (k.startsWith(name + ":") && !v.closed) throw new Conflict(`account ${name} has open children`);
      }
      a.closed = true;
    });
  }

  @@lg_reopen_account(«name») {
    return this._run(() => {
      checkAccount(name);
      const a = this._account(name);
      if (!a.closed) throw new Conflict(`account ${name} is open`);
      const parent = parentOf(name);
      if (parent && this._accounts.get(parent).closed) throw new Closed(`account ${parent} is closed`);
      a.closed = false;
    });
  }

  @@lg_children(«parent, after, limit») {
    return this._run(() => {
      if (parent !== "") checkAccount(parent);
      checkLimit(limit);
      if (parent !== "") this._account(parent);
      const prefix = parent ? parent + ":" : "";
      const depth = parent ? depthOf(parent) + 1 : 0;
      return [...this._accounts.keys()]
        .filter((n) => n.startsWith(prefix) && depthOf(n) === depth && n > after)
        .sort(cmp)
        .slice(0, limit);
    });
  }

  @@lg_accounts(«after, limit») {
    return this._run(() => {
      checkLimit(limit);
      return [...this._accounts.keys()].filter((n) => n > after).sort(cmp).slice(0, limit);
    });
  }

  @@lg_new_draft(«memo») {
    return this._run(() => {
      if (!isText(memo) || !MEMO.test(memo)) throw new Invalid(`bad memo ${memo}`);
      if (this._drafts.size >= DRAFTS_MAX) throw new Conflict("too many open drafts");
      const id = this._next++;
      this._drafts.set(id, { memo, lines: [] });
      return id;
    });
  }

  @@lg_draft_add(«draft, account, amount») {
    return this._run(() => {
      checkAccount(account);
      checkAmount(amount);
      if (amount === 0) throw new Invalid("a line needs a nonzero amount");
      const d = this._draft(draft);
      const a = this._account(account);
      if (a.closed) throw new Closed(`account ${account} is closed`);
      if (d.lines.some(([x]) => x === account)) throw new Conflict(`account ${account} is already on the draft`);
      if (d.lines.length >= LINES_MAX) throw new Conflict("the draft is full");
      d.lines.push([account, amount]);
    });
  }

  @@lg_draft_remove(«draft, account») {
    return this._run(() => {
      checkAccount(account);
      const d = this._draft(draft);
      const i = d.lines.findIndex(([x]) => x === account);
      if (i < 0) throw new NotFound(`account ${account} is not on the draft`);
      d.lines.splice(i, 1);
    });
  }

  @@lg_draft_lines(«draft») {
    return this._run(() => this._draft(draft).lines.map(([a, v]) => [a, v]));
  }

  @@lg_draft_imbalance(«draft, currency») {
    return this._run(() => {
      checkCode(currency);
      const d = this._draft(draft);
      this._currency(currency);
      let total = 0;
      for (const [a, v] of d.lines) if (this._accounts.get(a).currency === currency) total += v;
      return total;
    });
  }

  @@lg_draft_discard(«draft») {
    return this._run(() => {
      this._draft(draft);
      this._drafts.delete(draft);
    });
  }

  @@lg_drafts() {
    return this._run(() => [...this._drafts.keys()].sort((a, b) => a - b));
  }

  @@lg_post(«draft, key, date») {
    return this._run(() => {
      checkPostKey(key);
      checkDate(date);
      const seen = this._byKey(key);
      if (seen) return seen;
      const d = this._draft(draft);
      if (this._periods.has(Math.trunc(date / 100))) throw new Closed(`period ${Math.trunc(date / 100)} is closed`);
      if (d.lines.length < 2) throw new Invalid("an entry needs two lines");
      this._anyClosed(d.lines);
      const totals = new Map();
      for (const [a, v] of d.lines) {
        const cur = this._accounts.get(a).currency;
        totals.set(cur, (totals.get(cur) || 0) + v);
      }
      if ([...totals.values()].some((t) => t !== 0)) throw new Unbalanced("the lines do not sum to zero in every currency");
      return this._commit(date, key, d.memo, 0, d.lines, draft);
    });
  }

  @@lg_reverse(«seq, key, date») {
    return this._run(() => {
      checkPostKey(key);
      checkDate(date);
      const seen = this._byKey(key);
      if (seen) return seen;
      const e = this._entry(seq);
      if (date < e.date) throw new Invalid("a reversal cannot predate its entry");
      if (this._periods.has(Math.trunc(date / 100))) throw new Closed(`period ${Math.trunc(date / 100)} is closed`);
      if (this._entries.some((x) => x.reverses === seq)) throw new Conflict(`entry ${seq} is already reversed`);
      this._anyClosed(e.lines);
      return this._commit(date, key, e.memo, seq, e.lines.map(([a, v]) => [a, -v]), null);
    });
  }

  @@lg_entry_by_key(«key») {
    return this._run(() => {
      if (!isText(key) || !KEY.test(key)) throw new Invalid(`bad key ${key}`);
      const seq = this._byKey(key);
      if (!seq) throw new NotFound(`no entry with key ${key}`);
      return seq;
    });
  }

  @@lg_entry_date(«seq») {
    return this._run(() => this._entry(seq).date);
  }

  @@lg_entry_memo(«seq») {
    return this._run(() => this._entry(seq).memo);
  }

  @@lg_entry_key(«seq») {
    return this._run(() => this._entry(seq).key);
  }

  @@lg_entry_lines(«seq») {
    return this._run(() => this._entry(seq).lines.map(([a, v]) => [a, v]));
  }

  @@lg_entry_reverses(«seq») {
    return this._run(() => this._entry(seq).reverses);
  }

  @@lg_entry_reversed_by(«seq») {
    return this._run(() => {
      this._entry(seq);
      const x = this._entries.find((y) => y.reverses === seq);
      return x ? x.seq : 0;
    });
  }

  @@lg_last_seq() {
    return this._run(() => this._entries.length);
  }

  @@lg_entries_dated(«first, last, after, limit») {
    return this._run(() => {
      checkDate(first);
      checkDate(last);
      if (first > last) throw new Invalid("first date after last");
      checkSeq(after);
      checkLimit(limit);
      return this._entries.filter((e) => e.seq > after && first <= e.date && e.date <= last).slice(0, limit).map((e) => e.seq);
    });
  }

  @@lg_keys(«prefix, after, limit») {
    return this._run(() => {
      checkLimit(limit);
      return this._entries
        .filter((e) => e.key !== "" && e.key.startsWith(prefix) && e.key > after)
        .map((e) => [e.key, e.seq])
        .sort((a, b) => cmp(a[0], b[0]))
        .slice(0, limit);
    });
  }

  @@lg_balance(«account, asOf») {
    return this._run(() => {
      checkAccount(account);
      this._checkAsOf(asOf);
      this._account(account);
      return this._sum(asOf, (a) => a === account);
    });
  }

  @@lg_rollup(«account, asOf») {
    return this._run(() => {
      checkAccount(account);
      this._checkAsOf(asOf);
      this._account(account);
      return this._sum(asOf, (a) => a === account || a.startsWith(account + ":"));
    });
  }

  @@lg_register(«account, after, limit») {
    return this._run(() => {
      checkAccount(account);
      checkSeq(after);
      checkLimit(limit);
      this._account(account);
      const out = [];
      for (const e of this._entries) {
        if (e.seq <= after) continue;
        for (const [a, v] of e.lines) if (a === account) out.push([e.seq, v]);
      }
      return out.slice(0, limit);
    });
  }

  @@lg_close_period(«period») {
    return this._run(() => {
      checkPeriod(period);
      if (this._periods.has(period)) throw new Conflict(`period ${period} is already closed`);
      this._periods.add(period);
    });
  }

  @@lg_reopen_period(«period») {
    return this._run(() => {
      checkPeriod(period);
      if (!this._periods.has(period)) throw new Conflict(`period ${period} is open`);
      this._periods.delete(period);
    });
  }

  @@lg_period_closed(«period») {
    return this._run(() => {
      checkPeriod(period);
      return this._periods.has(period);
    });
  }

  @@lg_closed_periods(«after, limit») {
    return this._run(() => {
      checkSeq(after);
      checkLimit(limit);
      return [...this._periods].filter((p) => p > after).sort((a, b) => a - b).slice(0, limit);
    });
  }
}

// Loads the store. Not counted as a call.
function connect() {
  let text = "";
  try {
    text = fs.readFileSync(FIXTURE, "utf8");
  } catch {
    text = "";
  }
  return new Client(text, STATE);
}

module.exports = { connect, LibError, Invalid, NotFound, Conflict, Unbalanced, Closed, Retryable };
