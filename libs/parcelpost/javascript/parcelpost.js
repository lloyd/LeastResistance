"use strict";
// parcelpost: a shipping service with a tracking state machine. See parcelpost.md.
const fs = require("fs");

const FIXTURE = "parcelpost_fixture.txt";
const STATE = "parcelpost_state.txt";
const ACCOUNT = /^[a-z0-9_]{1,16}$/;
const CARRIER = /^[a-z]{1,16}$/;
const CITY = /^[a-z]{1,20}$/;
const DIGITS = /^[0-9]*$/;
const TRACKING = /^([A-Z]{1,16})([0-9]{6,9})$/;
const ID = /^[1-9][0-9]{0,8}$/;
const STATUSES = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"];
const SCANS = new Map([
  ["accept labeled", "in_transit"],
  ["arrive in_transit", "in_transit"],
  ["depart in_transit", "in_transit"],
  ["out in_transit", "out_for_delivery"],
  ["miss out_for_delivery", "in_transit"],
  ["deliver out_for_delivery", "delivered"],
  ["lose in_transit", "lost"],
]);
const CODES = new Set([...SCANS.keys()].map((k) => k.split(" ")[0]));
const MAX_AMOUNT = 1000000000;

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
class Denied extends LibError { constructor(m) { super("denied", m); } }
class BadAddress extends LibError { constructor(m) { super("bad_address", m); } }
class Unavailable extends LibError { constructor(m) { super("unavailable", m); } }
class Expired extends LibError { constructor(m) { super("expired", m); } }
class Insufficient extends LibError { constructor(m) { super("insufficient", m); } }
class Retryable extends LibError { constructor(m) { super("retryable", m); } }
class Illegal extends LibError { constructor(m) { super("illegal", m); } }

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const cmpList = (a, b) => {
  for (let i = 0; i < a.length; i++) {
    const c = typeof a[i] === "number" ? a[i] - b[i] : cmp(a[i], b[i]);
    if (c !== 0) return c;
  }
  return 0;
};
const num = (s) => (s === "-" || s === "" ? 0 : Number(s.slice(1)));
const ref = (letter, n) => (n ? `${letter}${n}` : "-");
const isStr = (s) => typeof s === "string";
const sortedNums = (m) => [...m.keys()].sort((a, b) => a - b);

class Client {
  constructor(text, save) {
    this._save = save;
    this._calls = 0;
    this._ttl = 5;
    this._seq = 0;
    this._qseq = 0;
    this._countries = new Map();
    this._carriers = new Map();
    this._rates = new Map();
    this._fails = new Set();
    this._tries = new Map();
    this._accounts = new Map();
    this._addresses = new Map();
    this._parcels = new Map();
    this._labels = new Map();
    this._pickups = new Map();
    this._quotes = new Map();
    let acct = null;
    let parcel = null;
    let pickup = null;
    for (const line of text.split("\n")) {
      const f = line.split(/\s+/).filter(Boolean);
      if (f.length === 0) continue;
      switch (f[0]) {
        case "ttl": this._ttl = Number(f[1]); break;
        case "seq": this._seq = Number(f[1]); break;
        case "country": this._countries.set(f[1], [Number(f[2]), Number(f[3])]); break;
        case "carrier": this._carriers.set(f[1], f[2] === "up"); break;
        case "rate": this._rates.set(`${f[1]} ${f[2]} ${Number(f[3])}`, [f[1], f[2], Number(f[3]), Number(f[4]), Number(f[5])]); break;
        case "fail": this._fails.add(`${f[1]} ${f[2]} ${Number(f[3])}`); break;
        case "tries": this._tries.set(`${f[1]} ${f[2]}`, Number(f[3])); break;
        case "account":
          acct = { balance: Number(f[2]), status: f[3], ledger: [] };
          this._accounts.set(f[1], acct);
          break;
        case "ledger": acct.ledger.push([Number(f[1]), f[2]]); break;
        case "address": this._addresses.set(num(f[1]), { account: f[2], country: f[3], postal: f[4], city: f[5] }); break;
        case "parcel":
          parcel = {
            account: f[2], status: f[3], weight: Number(f[4]), size: [Number(f[5]), Number(f[6]), Number(f[7])],
            from: num(f[8]), to: num(f[9]), origin: num(f[10]), prev: f[11], reason: f[12], events: [],
          };
          this._parcels.set(num(f[1]), parcel);
          break;
        case "event": parcel.events.push([f[1], f[2]]); break;
        case "label":
          this._labels.set(num(f[1]), { parcel: num(f[2]), carrier: f[3], service: f[4], price: Number(f[5]), status: f[6] });
          break;
        case "pickup":
          pickup = { account: f[2], address: num(f[3]), day: Number(f[4]), status: f[5], members: [] };
          this._pickups.set(num(f[1]), pickup);
          break;
        case "member": pickup.members.push(num(f[1])); break;
      }
    }
  }

  _dump() {
    const out = [`ttl ${this._ttl}`, `seq ${this._seq}`];
    for (const cc of [...this._countries.keys()].sort(cmp)) {
      const [digits, zone] = this._countries.get(cc);
      out.push(`country ${cc} ${digits} ${zone}`);
    }
    for (const name of [...this._carriers.keys()].sort(cmp)) out.push(`carrier ${name} ${this._carriers.get(name) ? "up" : "down"}`);
    for (const r of [...this._rates.values()].sort(cmpList)) out.push(`rate ${r.join(" ")}`);
    const fails = [...this._fails].map((k) => k.split(" ")).map(([op, a, n]) => [op, a, Number(n)]);
    for (const [op, a, n] of fails.sort(cmpList)) out.push(`fail ${op} ${a} ${n}`);
    for (const k of [...this._tries.keys()].sort((a, b) => cmpList(a.split(" "), b.split(" ")))) out.push(`tries ${k} ${this._tries.get(k)}`);
    for (const name of [...this._accounts.keys()].sort(cmp)) {
      const a = this._accounts.get(name);
      out.push(`account ${name} ${a.balance} ${a.status}`);
      for (const [amount, memo] of a.ledger) out.push(`ledger ${amount} ${memo}`);
    }
    for (const n of sortedNums(this._addresses)) {
      const a = this._addresses.get(n);
      out.push(`address A${n} ${a.account} ${a.country} ${a.postal} ${a.city}`);
    }
    for (const n of sortedNums(this._parcels)) {
      const p = this._parcels.get(n);
      out.push(`parcel P${n} ${p.account} ${p.status} ${p.weight} ${p.size.join(" ")} ${ref("A", p.from)} ${ref("A", p.to)} ${ref("P", p.origin)} ${p.prev} ${p.reason}`);
      for (const [code, place] of p.events) out.push(`event ${code} ${place}`);
    }
    for (const n of sortedNums(this._labels)) {
      const l = this._labels.get(n);
      out.push(`label L${n} P${l.parcel} ${l.carrier} ${l.service} ${l.price} ${l.status}`);
    }
    for (const n of sortedNums(this._pickups)) {
      const k = this._pickups.get(n);
      out.push(`pickup K${n} ${k.account} A${k.address} ${k.day} ${k.status}`);
      for (const m of k.members) out.push(`member P${m}`);
    }
    return out.map((x) => x + "\n").join("");
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  static _name(s, pattern = ACCOUNT) {
    if (!isStr(s) || !pattern.test(s)) throw new Invalid(`bad name ${s}`);
    return s;
  }

  static _id(s, letter) {
    if (!isStr(s) || s.length < 2 || s[0] !== letter || !ID.test(s.slice(1))) throw new Invalid(`bad identifier ${s}`);
    return Number(s.slice(1));
  }

  static _int(v, lo, hi = null) {
    if (!Number.isSafeInteger(v) || v < lo || (hi !== null && v > hi)) throw new Invalid(`bad number ${v}`);
    return v;
  }

  static _statusFilter(s) {
    if (!isStr(s) || (s !== "" && !STATUSES.includes(s))) throw new Invalid(`bad status ${s}`);
    return s;
  }

  _account(name) {
    if (!this._accounts.has(name)) throw new NotFound(`no account ${name}`);
    return this._accounts.get(name);
  }

  static _get(table, n, what) {
    if (!table.has(n)) throw new NotFound(`no ${what} ${n}`);
    return table.get(n);
  }

  _carrier(name) {
    if (!this._carriers.has(name)) throw new NotFound(`no carrier ${name}`);
    return this._carriers.get(name);
  }

  _quote(n) {
    const q = Client._get(this._quotes, n, "quote");
    if (this._expired(q)) throw new Expired(`quote Q${n} expired`);
    return q;
  }

  _expired(q) {
    return this._calls - q.made > this._ttl || Client._billable(this._parcels.get(q.parcel)) !== q.weight;
  }

  static _billable(p) {
    const [l, w, h] = p.size;
    return Math.max(p.weight, Math.floor((l * w * h + 4) / 5));
  }

  _zone(n) {
    return this._countries.get(this._addresses.get(n).country)[1];
  }

  _validate(country, postal, city) {
    if (!isStr(country) || !this._countries.has(country)) throw new BadAddress(`unknown country ${country}`);
    const [digits, zone] = this._countries.get(country);
    if (!isStr(postal) || postal.length !== digits || !DIGITS.test(postal)) throw new BadAddress(`bad postal code ${postal}`);
    if (!isStr(city) || !CITY.test(city)) throw new BadAddress(`bad city ${city}`);
    return zone;
  }

  _attempt(op, account) {
    const key = `${op} ${account}`;
    const n = (this._tries.get(key) || 0) + 1;
    this._tries.set(key, n);
    if (this._fails.has(`${key} ${n}`)) throw new Retryable(`${op} attempt ${n} for ${account} failed`);
  }

  _openPickupOf(parcel) {
    for (const n of sortedNums(this._pickups)) {
      const k = this._pickups.get(n);
      if (k.status === "open" && k.members.includes(parcel)) return n;
    }
    return 0;
  }

  _newId() {
    this._seq++;
    return this._seq;
  }

  _liveLabelOf(parcel) {
    for (const n of sortedNums(this._labels)) {
      const l = this._labels.get(n);
      if (l.parcel === parcel && l.status === "active") return n;
    }
    return 0;
  }

  _openAccount(name) {
    const a = this._account(name);
    if (a.status === "closed") throw new Denied(`account ${name} is closed`);
    return a;
  }

  // Accounts

  @@pp_open_account(«account») {
    return this._run(() => {
      Client._name(account);
      if (this._accounts.has(account)) throw new Conflict(`account ${account} exists`);
      this._accounts.set(account, { balance: 0, status: "open", ledger: [] });
    });
  }

  @@pp_close_account(«account») {
    return this._run(() => {
      const a = this._account(Client._name(account));
      if (a.status === "closed") throw new Conflict(`account ${account} is closed`);
      if (a.balance !== 0) throw new Conflict(`account ${account} has funds`);
      a.status = "closed";
    });
  }

  @@pp_balance(«account») {
    return this._run(() => this._account(Client._name(account)).balance);
  }

  @@pp_account_status(«account») {
    return this._run(() => this._account(Client._name(account)).status);
  }

  @@pp_deposit(«account, amount») {
    return this._run(() => {
      Client._name(account);
      Client._int(amount, 1, MAX_AMOUNT);
      const a = this._openAccount(account);
      a.balance += amount;
      a.ledger.push([amount, "deposit"]);
      return a.balance;
    });
  }

  @@pp_withdraw(«account, amount») {
    return this._run(() => {
      Client._name(account);
      Client._int(amount, 1, MAX_AMOUNT);
      const a = this._openAccount(account);
      if (a.balance < amount) throw new Insufficient(`account ${account} has ${a.balance}`);
      a.balance -= amount;
      a.ledger.push([-amount, "withdraw"]);
      return a.balance;
    });
  }

  @@pp_list_accounts(«after, limit») {
    return this._run(() => {
      if (!isStr(after)) throw new Invalid("bad after");
      Client._int(limit, 1, 50);
      return [...this._accounts.keys()].filter((n) => n > after).sort(cmp).slice(0, limit);
    });
  }

  @@pp_ledger(«account, offset, limit») {
    return this._run(() => {
      Client._name(account);
      Client._int(offset, 0);
      Client._int(limit, 1, 50);
      return this._account(account).ledger.slice(offset, offset + limit).map(([a, m]) => [a, m]);
    });
  }

  @@pp_ledger_size(«account») {
    return this._run(() => this._account(Client._name(account)).ledger.length);
  }

  // Addresses

  @@pp_add_address(«account, country, postal, city») {
    return this._run(() => {
      this._openAccount(Client._name(account));
      this._validate(country, postal, city);
      const n = this._newId();
      this._addresses.set(n, { account, country, postal, city });
      return `A${n}`;
    });
  }

  @@pp_check_address(«country, postal, city») {
    return this._run(() => this._validate(country, postal, city));
  }

  @@pp_address_zone(«address») {
    return this._run(() => {
      const n = Client._id(address, "A");
      Client._get(this._addresses, n, "address");
      return this._zone(n);
    });
  }

  @@pp_address_owner(«address») {
    return this._run(() => Client._get(this._addresses, Client._id(address, "A"), "address").account);
  }

  @@pp_list_addresses(«account, offset, limit») {
    return this._run(() => {
      Client._name(account);
      Client._int(offset, 0);
      Client._int(limit, 1, 50);
      this._account(account);
      const ids = sortedNums(this._addresses).filter((n) => this._addresses.get(n).account === account);
      return ids.slice(offset, offset + limit).map((n) => `A${n}`);
    });
  }

  @@pp_remove_address(«address») {
    return this._run(() => {
      const n = Client._id(address, "A");
      Client._get(this._addresses, n, "address");
      for (const p of this._parcels.values()) {
        if (p.status !== "cancelled" && (p.from === n || p.to === n)) throw new Conflict(`address ${address} is in use`);
      }
      for (const k of this._pickups.values()) {
        if (k.status === "open" && k.address === n) throw new Conflict(`address ${address} has a pickup`);
      }
      this._addresses.delete(n);
    });
  }

  // Parcels

  static _checkSize(weight, length, width, height) {
    Client._int(weight, 1, 70000);
    for (const side of [length, width, height]) Client._int(side, 1, 200);
  }

  @@pp_create_parcel(«account, weight, length, width, height») {
    return this._run(() => {
      Client._name(account);
      Client._checkSize(weight, length, width, height);
      this._openAccount(account);
      const n = this._newId();
      this._parcels.set(n, {
        account, status: "created", weight, size: [length, width, height], from: 0, to: 0, origin: 0,
        prev: "-", reason: "-", events: [["create", "-"]],
      });
      return `P${n}`;
    });
  }

  @@pp_set_route(«parcel, from, to») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      const a = Client._id(from, "A");
      const b = Client._id(to, "A");
      const p = Client._get(this._parcels, n, "parcel");
      const src = Client._get(this._addresses, a, "address");
      const dst = Client._get(this._addresses, b, "address");
      if (p.status !== "created") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      if (src.account !== p.account || dst.account !== p.account) throw new Denied("address of another account");
      if (a === b) throw new BadAddress("route starts where it ends");
      p.from = a;
      p.to = b;
    });
  }

  _parcel(parcel) {
    return Client._get(this._parcels, Client._id(parcel, "P"), "parcel");
  }

  @@pp_parcel_status(«parcel») {
    return this._run(() => this._parcel(parcel).status);
  }

  @@pp_parcel_owner(«parcel») {
    return this._run(() => this._parcel(parcel).account);
  }

  @@pp_parcel_route(«parcel») {
    return this._run(() => {
      const p = this._parcel(parcel);
      if (!p.from) throw new Conflict(`parcel ${parcel} has no route`);
      return [`A${p.from}`, `A${p.to}`];
    });
  }

  @@pp_parcel_weight(«parcel») {
    return this._run(() => this._parcel(parcel).weight);
  }

  @@pp_billable_weight(«parcel») {
    return this._run(() => Client._billable(this._parcel(parcel)));
  }

  @@pp_resize_parcel(«parcel, weight, length, width, height») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._checkSize(weight, length, width, height);
      const p = Client._get(this._parcels, n, "parcel");
      if (p.status !== "created") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      p.weight = weight;
      p.size = [length, width, height];
    });
  }

  @@pp_cancel_parcel(«parcel») {
    return this._run(() => {
      const p = this._parcel(parcel);
      if (p.status !== "created") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      p.status = "cancelled";
      p.events.push(["cancel", "-"]);
    });
  }

  _accountParcels(account, status) {
    return sortedNums(this._parcels).filter((n) => {
      const p = this._parcels.get(n);
      return p.account === account && (status === "" || p.status === status);
    });
  }

  @@pp_list_parcels(«account, status, offset, limit») {
    return this._run(() => {
      Client._name(account);
      Client._statusFilter(status);
      Client._int(offset, 0);
      Client._int(limit, 1, 50);
      this._account(account);
      return this._accountParcels(account, status).slice(offset, offset + limit).map((n) => `P${n}`);
    });
  }

  @@pp_count_parcels(«account, status») {
    return this._run(() => {
      Client._name(account);
      Client._statusFilter(status);
      this._account(account);
      return this._accountParcels(account, status).length;
    });
  }

  @@pp_parcel_label(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._get(this._parcels, n, "parcel");
      const label = this._liveLabelOf(n);
      if (!label) throw new NotFound(`parcel ${parcel} has no label`);
      return `L${label}`;
    });
  }

  @@pp_parcel_pickup(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._get(this._parcels, n, "parcel");
      const k = this._openPickupOf(n);
      if (!k) throw new NotFound(`parcel ${parcel} is on no pickup`);
      return `K${k}`;
    });
  }

  // Carriers and quotes

  @@pp_list_carriers() {
    return this._run(() => [...this._carriers.keys()].sort(cmp));
  }

  @@pp_carrier_up(«carrier») {
    return this._run(() => this._carrier(Client._name(carrier, CARRIER)));
  }

  @@pp_list_services(«carrier») {
    return this._run(() => {
      this._carrier(Client._name(carrier, CARRIER));
      const s = new Set([...this._rates.values()].filter((r) => r[0] === carrier).map((r) => r[1]));
      return [...s].sort(cmp);
    });
  }

  @@pp_get_quote(«parcel, carrier, service») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._name(carrier, CARRIER);
      Client._name(service, CARRIER);
      const p = Client._get(this._parcels, n, "parcel");
      const up = this._carrier(carrier);
      if (p.status !== "created") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      if (!p.from) throw new Conflict(`parcel ${parcel} has no route`);
      if (!up) throw new Unavailable(`carrier ${carrier} is down`);
      const zone = 1 + Math.abs(this._zone(p.from) - this._zone(p.to));
      const rate = this._rates.get(`${carrier} ${service} ${zone}`);
      if (!rate) throw new NotFound(`no ${carrier} ${service} rate for zone ${zone}`);
      const weight = Client._billable(p);
      this._qseq++;
      this._quotes.set(this._qseq, {
        parcel: n, carrier, service, price: rate[3] + rate[4] * Math.floor((weight + 999) / 1000), made: this._calls, weight,
      });
      return `Q${this._qseq}`;
    });
  }

  @@pp_quote_price(«quote») {
    return this._run(() => this._quote(Client._id(quote, "Q")).price);
  }

  @@pp_quote_left(«quote») {
    return this._run(() => {
      const q = this._quote(Client._id(quote, "Q"));
      return this._ttl - (this._calls - q.made);
    });
  }

  @@pp_quote_parcel(«quote») {
    return this._run(() => `P${this._quote(Client._id(quote, "Q")).parcel}`);
  }

  @@pp_quote_service(«quote») {
    return this._run(() => {
      const q = this._quote(Client._id(quote, "Q"));
      return [q.carrier, q.service];
    });
  }

  @@pp_list_quotes(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._get(this._parcels, n, "parcel");
      return sortedNums(this._quotes)
        .filter((k) => this._quotes.get(k).parcel === n && !this._expired(this._quotes.get(k)))
        .map((k) => `Q${k}`);
    });
  }

  // Labels

  @@pp_buy_label(«quote») {
    return this._run(() => {
      const q = this._quote(Client._id(quote, "Q"));
      const p = this._parcels.get(q.parcel);
      if (p.status !== "created") throw new Conflict(`parcel P${q.parcel} is ${p.status}`);
      if (!this._carriers.get(q.carrier)) throw new Unavailable(`carrier ${q.carrier} is down`);
      const a = this._accounts.get(p.account);
      if (a.balance < q.price) throw new Insufficient(`account ${p.account} has ${a.balance}`);
      this._attempt("label", p.account);
      const n = this._newId();
      this._labels.set(n, { parcel: q.parcel, carrier: q.carrier, service: q.service, price: q.price, status: "active" });
      a.balance -= q.price;
      a.ledger.push([-q.price, `L${n}`]);
      p.status = "labeled";
      p.events.push(["label", "-"]);
      return `L${n}`;
    });
  }

  _label(label) {
    return Client._get(this._labels, Client._id(label, "L"), "label");
  }

  @@pp_label_price(«label») {
    return this._run(() => this._label(label).price);
  }

  @@pp_label_tracking(«label») {
    return this._run(() => {
      const l = this._label(label);
      return l.carrier.toUpperCase() + label.slice(1).padStart(6, "0");
    });
  }

  @@pp_label_parcel(«label») {
    return this._run(() => `P${this._label(label).parcel}`);
  }

  @@pp_label_status(«label») {
    return this._run(() => this._label(label).status);
  }

  @@pp_label_carrier(«label») {
    return this._run(() => {
      const l = this._label(label);
      return [l.carrier, l.service];
    });
  }

  @@pp_void_label(«label») {
    return this._run(() => {
      const l = this._label(label);
      const p = this._parcels.get(l.parcel);
      if (l.status === "void") throw new Conflict(`label ${label} is void`);
      if (p.status !== "labeled") throw new Conflict(`parcel P${l.parcel} is ${p.status}`);
      if (this._openPickupOf(l.parcel)) throw new Conflict(`parcel P${l.parcel} is on a pickup`);
      this._attempt("void", p.account);
      const a = this._accounts.get(p.account);
      a.balance += l.price;
      a.ledger.push([l.price, label]);
      l.status = "void";
      p.status = "created";
      p.events.push(["void", "-"]);
      return l.price;
    });
  }

  @@pp_find_tracking(«tracking») {
    return this._run(() => {
      const m = isStr(tracking) ? TRACKING.exec(tracking) : null;
      if (!m) throw new Invalid(`bad tracking number ${tracking}`);
      const n = Number(m[2]);
      const l = this._labels.get(n);
      if (!l || l.status !== "active" || l.carrier !== m[1].toLowerCase() || String(n).padStart(6, "0") !== m[2]) {
        throw new NotFound(`no label with tracking number ${tracking}`);
      }
      return `P${l.parcel}`;
    });
  }

  @@pp_list_labels(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._get(this._parcels, n, "parcel");
      return sortedNums(this._labels).filter((k) => this._labels.get(k).parcel === n).map((k) => `L${k}`);
    });
  }

  // Pickups

  @@pp_create_pickup(«account, address, day») {
    return this._run(() => {
      Client._name(account);
      const n = Client._id(address, "A");
      Client._int(day, 1, 366);
      const a = this._account(account);
      const addr = Client._get(this._addresses, n, "address");
      if (a.status === "closed") throw new Denied(`account ${account} is closed`);
      if (addr.account !== account) throw new Denied(`address ${address} belongs to another account`);
      for (const k of this._pickups.values()) {
        if (k.status === "open" && k.address === n && k.day === day) throw new Conflict(`a pickup at ${address} on day ${day} exists`);
      }
      const k = this._newId();
      this._pickups.set(k, { account, address: n, day, status: "open", members: [] });
      return `K${k}`;
    });
  }

  @@pp_pickup_add(«pickup, parcel») {
    return this._run(() => {
      const k = Client._id(pickup, "K");
      const n = Client._id(parcel, "P");
      const pk = Client._get(this._pickups, k, "pickup");
      const p = Client._get(this._parcels, n, "parcel");
      if (pk.status !== "open") throw new Conflict(`pickup ${pickup} is ${pk.status}`);
      if (p.account !== pk.account) throw new Denied(`parcel ${parcel} belongs to another account`);
      if (p.status !== "labeled") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      if (this._openPickupOf(n)) throw new Conflict(`parcel ${parcel} is on a pickup`);
      if (p.from !== pk.address) throw new Conflict(`parcel ${parcel} does not start at the pickup`);
      pk.members.push(n);
    });
  }

  @@pp_pickup_remove(«pickup, parcel») {
    return this._run(() => {
      const k = Client._id(pickup, "K");
      const n = Client._id(parcel, "P");
      const pk = Client._get(this._pickups, k, "pickup");
      Client._get(this._parcels, n, "parcel");
      if (pk.status !== "open") throw new Conflict(`pickup ${pickup} is ${pk.status}`);
      const i = pk.members.indexOf(n);
      if (i < 0) throw new Conflict(`parcel ${parcel} is not on pickup ${pickup}`);
      pk.members.splice(i, 1);
    });
  }

  _pickup(pickup) {
    return Client._get(this._pickups, Client._id(pickup, "K"), "pickup");
  }

  @@pp_pickup_parcels(«pickup») {
    return this._run(() => this._pickup(pickup).members.map((n) => `P${n}`));
  }

  @@pp_pickup_status(«pickup») {
    return this._run(() => this._pickup(pickup).status);
  }

  @@pp_cancel_pickup(«pickup») {
    return this._run(() => {
      const pk = this._pickup(pickup);
      if (pk.status !== "open") throw new Conflict(`pickup ${pickup} is ${pk.status}`);
      pk.status = "cancelled";
      pk.members = [];
    });
  }

  @@pp_complete_pickup(«pickup») {
    return this._run(() => {
      const pk = this._pickup(pickup);
      if (pk.status !== "open") throw new Conflict(`pickup ${pickup} is ${pk.status}`);
      if (pk.members.length === 0) throw new Conflict(`pickup ${pickup} is empty`);
      this._attempt("pickup", pk.account);
      let accepted = 0;
      for (const n of pk.members) {
        const p = this._parcels.get(n);
        if (p.status === "labeled") {
          p.status = "in_transit";
          p.events.push(["accept", "pickup"]);
          accepted++;
        }
      }
      pk.status = "done";
      return accepted;
    });
  }

  @@pp_list_pickups(«account, offset, limit») {
    return this._run(() => {
      Client._name(account);
      Client._int(offset, 0);
      Client._int(limit, 1, 50);
      this._account(account);
      const ids = sortedNums(this._pickups).filter((n) => this._pickups.get(n).account === account);
      return ids.slice(offset, offset + limit).map((n) => `K${n}`);
    });
  }

  // Tracking

  @@pp_scan(«parcel, event, place») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      if (!CODES.has(event)) throw new Invalid(`bad event code ${event}`);
      Client._name(place);
      const p = Client._get(this._parcels, n, "parcel");
      const to = SCANS.get(`${event} ${p.status}`);
      if (to === undefined) throw new Illegal(`cannot ${event} a parcel that is ${p.status}`);
      p.status = to;
      p.events.push([event, place]);
      return to;
    });
  }

  @@pp_history(«parcel, after, limit») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._int(after, 0);
      Client._int(limit, 1, 20);
      return Client._get(this._parcels, n, "parcel").events.slice(after, after + limit).map(([c, p]) => [c, p]);
    });
  }

  @@pp_event_count(«parcel») {
    return this._run(() => this._parcel(parcel).events.length);
  }

  @@pp_hold(«parcel, reason») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._name(reason);
      const p = Client._get(this._parcels, n, "parcel");
      if (p.status !== "in_transit" && p.status !== "out_for_delivery") throw new Illegal(`cannot hold a parcel that is ${p.status}`);
      p.prev = p.status;
      p.reason = reason;
      p.status = "held";
      p.events.push(["hold", reason]);
    });
  }

  @@pp_release(«parcel») {
    return this._run(() => {
      const p = this._parcel(parcel);
      if (p.status !== "held") throw new Illegal(`cannot release a parcel that is ${p.status}`);
      p.status = p.prev;
      p.prev = "-";
      p.reason = "-";
      p.events.push(["release", "-"]);
      return p.status;
    });
  }

  @@pp_hold_reason(«parcel») {
    return this._run(() => {
      const p = this._parcel(parcel);
      if (p.status !== "held") throw new Conflict(`parcel ${parcel} is not held`);
      return p.reason;
    });
  }

  @@pp_create_return(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      const p = Client._get(this._parcels, n, "parcel");
      if (p.status !== "delivered") throw new Conflict(`parcel ${parcel} is ${p.status}`);
      for (const r of this._parcels.values()) {
        if (r.origin === n && r.status !== "cancelled") throw new Conflict(`parcel ${parcel} has a return`);
      }
      const r = this._newId();
      this._parcels.set(r, {
        account: p.account, status: "created", weight: p.weight, size: [...p.size], from: p.to, to: p.from, origin: n,
        prev: "-", reason: "-", events: [["create", "-"]],
      });
      p.events.push(["return", `P${r}`]);
      return `P${r}`;
    });
  }

  @@pp_return_of(«parcel») {
    return this._run(() => {
      const n = Client._id(parcel, "P");
      Client._get(this._parcels, n, "parcel");
      const found = sortedNums(this._parcels).filter((r) => this._parcels.get(r).origin === n);
      if (found.length === 0) throw new NotFound(`parcel ${parcel} has no return`);
      return `P${found[found.length - 1]}`;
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

module.exports = {
  connect, LibError, Invalid, NotFound, Conflict, Denied, BadAddress, Unavailable, Expired, Insufficient, Retryable, Illegal,
};
