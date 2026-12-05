"use strict";
// quant: exact integer quantities, a unit registry, registers and series. See quant.md.
const fs = require("fs");

const FIXTURE = "quant_fixture.txt";
const STATE = "quant_state.txt";
const UNIT = /^[A-Za-z][A-Za-z0-9_]{0,7}$/;
const DIM = /^[a-z]{1,12}$/;
const NAME = /^[a-z][a-z0-9_]{0,15}$/;
const TEXT = /^(-?)(0|[1-9][0-9]{0,9}) ([A-Za-z][A-Za-z0-9_]{0,7})$/;
const LIMIT = 1000000000;
const FACTOR_MAX = 10000;
const MAX_DIMENSIONS = 64;
const MAX_UNITS = 256;
const MAX_READINGS = 10000;
const MODES = ["floor", "ceil", "nearest", "exact"];

const BUILTIN_DIMENSIONS = { length: "m", mass: "g", time: "s", liquid: "ml" };
const BUILTIN_UNITS = {
  m: ["length", 1, 1], km: ["length", 1000, 1], cm: ["length", 1, 100],
  mm: ["length", 1, 1000], in: ["length", 127, 5000], ft: ["length", 381, 1250],
  yd: ["length", 1143, 1250],
  g: ["mass", 1, 1], kg: ["mass", 1000, 1], mg: ["mass", 1, 1000],
  s: ["time", 1, 1], ms: ["time", 1, 1000], min: ["time", 60, 1], h: ["time", 3600, 1],
  ml: ["liquid", 1, 1], cl: ["liquid", 10, 1], l: ["liquid", 1000, 1],
};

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
class Busy extends LibError { constructor(m) { super("busy", m); } }
class Mismatch extends LibError { constructor(m) { super("mismatch", m); } }
class Inexact extends LibError { constructor(m) { super("inexact", m); } }
class Insufficient extends LibError { constructor(m) { super("insufficient", m); } }
class Overflow extends LibError { constructor(m) { super("overflow", m); } }
class Full extends LibError { constructor(m) { super("full", m); } }

// An integer amount of a unit. Compare quantities of different units with the client.
class Quantity {
  constructor(amount, unit) {
    this.amount = amount;
    this.unit = unit;
  }
}

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const sortedKeys = (m) => [...m.keys()].sort(cmp);
const isInt = (v) => Number.isSafeInteger(v);

function check(re, s, what) {
  if (typeof s !== "string" || !re.test(s)) throw new Invalid(`bad ${what} ${s}`);
}

function checkQty(q) {
  const unit = q === null || typeof q !== "object" ? undefined : q.unit;
  const amount = q === null || typeof q !== "object" ? undefined : q.amount;
  check(UNIT, unit, "unit");
  if (!isInt(amount) || amount < -LIMIT || amount > LIMIT) throw new Invalid(`bad amount ${amount}`);
}

function checkMode(mode) {
  if (!MODES.includes(mode)) throw new Invalid(`bad mode ${mode}`);
}

function gcd(a, b) {
  while (b !== 0) [a, b] = [b, a % b];
  return a;
}

// n / d rounded by mode, for BigInt d > 0; products can pass 2^53, so this works in BigInt.
function divRound(n, d, mode) {
  let q = n / d;
  let r = n % d;
  if (r < 0n) {
    q -= 1n;
    r += d;
  }
  if (r !== 0n) {
    if (mode === "exact") throw new Inexact(`${n}/${d} is not whole`);
    if (mode === "ceil" || (mode === "nearest" && (2n * r > d || (2n * r === d && q % 2n !== 0n)))) q += 1n;
  }
  return q;
}

function bounded(v) {
  if (v < BigInt(-LIMIT) || v > BigInt(LIMIT)) throw new Overflow(`${v} is out of range`);
  return Number(v);
}

function parse(text) {
  const st = {
    capacity: 100,
    dims: new Map(Object.entries(BUILTIN_DIMENSIONS)),
    units: new Map(Object.entries(BUILTIN_UNITS).map(([u, [d, n, m]]) => [u, { dim: d, num: n, den: m }])),
    regs: new Map(),
    sealed: new Set(),
    jams: new Map(),
    series: new Map(),
  };
  let cur = null;
  for (const line of text.split("\n")) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length < 2) continue;
    if (f[0] === "capacity") {
      st.capacity = Number(f[1]);
    } else if (f[0] === "dimension" && f.length >= 3) {
      st.dims.set(f[1], f[2]);
      st.units.set(f[2], { dim: f[1], num: 1, den: 1 });
    } else if (f[0] === "unit" && f.length >= 5) {
      st.units.set(f[1], { dim: f[2], num: Number(f[3]), den: Number(f[4]) });
    } else if (f[0] === "register" && f.length >= 4) {
      st.regs.set(f[1], new Quantity(Number(f[2]), f[3]));
      if (f[4] === "sealed") st.sealed.add(f[1]);
    } else if (f[0] === "jam" && f.length >= 3) {
      st.jams.set(f[1], Number(f[2]));
    } else if (f[0] === "series") {
      if (!st.series.has(f[1])) st.series.set(f[1], []);
      cur = st.series.get(f[1]);
    } else if (f[0] === "reading" && f.length >= 3 && cur) {
      cur.push(new Quantity(Number(f[1]), f[2]));
    }
  }
  return st;
}

class Client {
  constructor(text, save) {
    const st = parse(text);
    this._capacity = st.capacity;
    this._dims = st.dims;
    this._units = st.units;
    this._regs = st.regs;
    this._sealed = st.sealed;
    this._jams = st.jams;
    this._series = st.series;
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    let out = `capacity ${this._capacity}\n`;
    const bases = new Set(this._dims.values());
    for (const d of sortedKeys(this._dims)) {
      if (!Object.hasOwn(BUILTIN_DIMENSIONS, d)) out += `dimension ${d} ${this._dims.get(d)}\n`;
    }
    for (const u of sortedKeys(this._units)) {
      if (Object.hasOwn(BUILTIN_UNITS, u) || bases.has(u)) continue;
      const d = this._units.get(u);
      out += `unit ${u} ${d.dim} ${d.num} ${d.den}\n`;
    }
    for (const r of sortedKeys(this._regs)) {
      const q = this._regs.get(r);
      out += `register ${r} ${q.amount} ${q.unit}${this._sealed.has(r) ? " sealed" : ""}\n`;
    }
    for (const r of sortedKeys(this._jams)) {
      if (this._jams.get(r) > 0) out += `jam ${r} ${this._jams.get(r)}\n`;
    }
    for (const s of sortedKeys(this._series)) {
      out += `series ${s}\n`;
      for (const q of this._series.get(s)) out += `reading ${q.amount} ${q.unit}\n`;
    }
    return out;
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  _unit(u) {
    if (!this._units.has(u)) throw new NotFound(`no unit ${u}`);
    return this._units.get(u);
  }

  _dimBase(dimension) {
    check(DIM, dimension, "dimension");
    if (!this._dims.has(dimension)) throw new NotFound(`no dimension ${dimension}`);
    return this._dims.get(dimension);
  }

  _reg(name) {
    if (!this._regs.has(name)) throw new NotFound(`no register ${name}`);
    return this._regs.get(name);
  }

  _writable(name) {
    if (this._sealed.has(name)) throw new Denied(`register ${name} is sealed`);
    const n = this._jams.get(name) || 0;
    if (n > 0) {
      this._jams.set(name, n - 1);
      throw new Busy(`register ${name} is busy`);
    }
  }

  // q's amount in unit, rounded by mode, as a BigInt; the caller checks overflow.
  _into(q, unit, mode) {
    const from = this._units.get(q.unit);
    const to = this._units.get(unit);
    if (from.dim !== to.dim) throw new Mismatch(`${q.unit} is ${from.dim}, ${unit} is ${to.dim}`);
    return divRound(BigInt(q.amount) * BigInt(from.num) * BigInt(to.den), BigInt(from.den) * BigInt(to.num), mode);
  }

  _combine(a, b, sign) {
    checkQty(a);
    checkQty(b);
    this._unit(a.unit);
    this._unit(b.unit);
    const v = this._into(b, a.unit, "exact");
    return new Quantity(bounded(BigInt(a.amount) + sign * v), a.unit);
  }

  _move(name, q, sign) {
    check(NAME, name, "register name");
    checkQty(q);
    const cur = this._reg(name);
    this._unit(q.unit);
    this._writable(name);
    const v = BigInt(cur.amount) + sign * this._into(q, cur.unit, "exact");
    if (sign < 0n && v < 0n) throw new Insufficient(`register ${name} holds ${cur.amount} ${cur.unit}`);
    const next = new Quantity(bounded(v), cur.unit);
    this._regs.set(name, next);
    return new Quantity(next.amount, next.unit);
  }

  _seriesOf(series) {
    check(NAME, series, "series name");
    if (!this._series.has(series)) throw new NotFound(`no series ${series}`);
    return this._series.get(series);
  }

  @@qu_dimensions() {
    return this._run(() => sortedKeys(this._dims));
  }

  @@qu_units(«dimension») {
    return this._run(() => {
      this._dimBase(dimension);
      return sortedKeys(this._units).filter((u) => this._units.get(u).dim === dimension);
    });
  }

  @@qu_dimension_of(«unit») {
    return this._run(() => {
      check(UNIT, unit, "unit");
      return this._unit(unit).dim;
    });
  }

  @@qu_factor(«unit») {
    return this._run(() => {
      check(UNIT, unit, "unit");
      const d = this._unit(unit);
      return [d.num, d.den];
    });
  }

  @@qu_base_unit(«dimension») {
    return this._run(() => this._dimBase(dimension));
  }

  @@qu_define_unit(«name, base, num, den») {
    return this._run(() => {
      check(UNIT, name, "unit");
      check(UNIT, base, "unit");
      for (const v of [num, den]) {
        if (!isInt(v) || v < 1 || v > FACTOR_MAX) throw new Invalid(`bad factor part ${v}`);
      }
      const b = this._unit(base);
      if (this._units.has(name)) throw new Conflict(`unit ${name} exists`);
      let n = b.num * num;
      let m = b.den * den;
      const g = gcd(n, m);
      n /= g;
      m /= g;
      if (n > FACTOR_MAX || m > FACTOR_MAX) throw new Overflow(`factor ${n}/${m} is too large`);
      if (this._units.size >= MAX_UNITS) throw new Full("too many units");
      this._units.set(name, { dim: b.dim, num: n, den: m });
    });
  }

  @@qu_define_dimension(«dimension, unit») {
    return this._run(() => {
      check(DIM, dimension, "dimension");
      check(UNIT, unit, "unit");
      if (this._dims.has(dimension)) throw new Conflict(`dimension ${dimension} exists`);
      if (this._units.has(unit)) throw new Conflict(`unit ${unit} exists`);
      if (this._dims.size >= MAX_DIMENSIONS || this._units.size >= MAX_UNITS) throw new Full("too many dimensions or units");
      this._dims.set(dimension, unit);
      this._units.set(unit, { dim: dimension, num: 1, den: 1 });
    });
  }

  @@qu_remove_unit(«name») {
    return this._run(() => {
      check(UNIT, name, "unit");
      const d = this._unit(name);
      if (Object.hasOwn(BUILTIN_UNITS, name) || this._dims.get(d.dim) === name) throw new Denied(`unit ${name} cannot be removed`);
      for (const q of this._regs.values()) if (q.unit === name) throw new Conflict(`unit ${name} is in use`);
      for (const log of this._series.values()) {
        for (const q of log) if (q.unit === name) throw new Conflict(`unit ${name} is in use`);
      }
      this._units.delete(name);
    });
  }

  @@qu_make(«amount, unit») {
    return this._run(() => {
      const q = new Quantity(amount, unit);
      checkQty(q);
      this._unit(unit);
      return q;
    });
  }

  @@qu_parse(«text») {
    return this._run(() => {
      const m = typeof text === "string" ? TEXT.exec(text) : null;
      if (!m) throw new Invalid(`bad quantity text ${text}`);
      const v = Number(m[2]);
      if (v > LIMIT) throw new Invalid(`amount out of range in ${text}`);
      this._unit(m[3]);
      return new Quantity(m[1] ? -v || 0 : v, m[3]);
    });
  }

  @@qu_format(«q») {
    return this._run(() => {
      checkQty(q);
      this._unit(q.unit);
      return `${q.amount} ${q.unit}`;
    });
  }

  @@qu_convert(«q, unit, mode») {
    return this._run(() => {
      checkQty(q);
      check(UNIT, unit, "unit");
      checkMode(mode);
      this._unit(q.unit);
      this._unit(unit);
      return new Quantity(bounded(this._into(q, unit, mode)), unit);
    });
  }

  @@qu_add(«a, b») {
    return this._run(() => this._combine(a, b, 1n));
  }

  @@qu_sub(«a, b») {
    return this._run(() => this._combine(a, b, -1n));
  }

  @@qu_scale(«q, num, den, mode») {
    return this._run(() => {
      checkQty(q);
      if (!isInt(num) || num < -FACTOR_MAX || num > FACTOR_MAX) throw new Invalid(`bad numerator ${num}`);
      if (!isInt(den) || den < 1 || den > FACTOR_MAX) throw new Invalid(`bad denominator ${den}`);
      checkMode(mode);
      this._unit(q.unit);
      return new Quantity(bounded(divRound(BigInt(q.amount) * BigInt(num), BigInt(den), mode)), q.unit);
    });
  }

  @@qu_compare(«a, b») {
    return this._run(() => {
      checkQty(a);
      checkQty(b);
      const da = this._unit(a.unit);
      const db = this._unit(b.unit);
      if (da.dim !== db.dim) throw new Mismatch(`${a.unit} is ${da.dim}, ${b.unit} is ${db.dim}`);
      const x = BigInt(a.amount) * BigInt(da.num) * BigInt(db.den);
      const y = BigInt(b.amount) * BigInt(db.num) * BigInt(da.den);
      return x < y ? -1 : x > y ? 1 : 0;
    });
  }

  @@qu_store(«name, q») {
    return this._run(() => {
      check(NAME, name, "register name");
      checkQty(q);
      this._unit(q.unit);
      this._writable(name);
      if (!this._regs.has(name) && this._regs.size >= this._capacity) throw new Full("no free register");
      this._regs.set(name, new Quantity(q.amount, q.unit));
    });
  }

  @@qu_load(«name») {
    return this._run(() => {
      check(NAME, name, "register name");
      const q = this._reg(name);
      return new Quantity(q.amount, q.unit);
    });
  }

  @@qu_clear(«name») {
    return this._run(() => {
      check(NAME, name, "register name");
      this._reg(name);
      this._writable(name);
      this._regs.delete(name);
    });
  }

  @@qu_exists(«name») {
    return this._run(() => {
      check(NAME, name, "register name");
      return this._regs.has(name);
    });
  }

  @@qu_registers(«prefix, after, limit») {
    return this._run(() => {
      if (typeof prefix !== "string" || typeof after !== "string") throw new Invalid("prefix and after must be text");
      if (!isInt(limit) || limit < 1 || limit > 100) throw new Invalid(`bad limit ${limit}`);
      return sortedKeys(this._regs).filter((r) => r.startsWith(prefix) && r > after).slice(0, limit);
    });
  }

  @@qu_deposit(«name, q») {
    return this._run(() => this._move(name, q, 1n));
  }

  @@qu_withdraw(«name, q») {
    return this._run(() => this._move(name, q, -1n));
  }

  @@qu_rebase(«name, unit, mode») {
    return this._run(() => {
      check(NAME, name, "register name");
      check(UNIT, unit, "unit");
      checkMode(mode);
      const cur = this._reg(name);
      this._unit(unit);
      this._writable(name);
      const q = new Quantity(bounded(this._into(cur, unit, mode)), unit);
      this._regs.set(name, q);
      return new Quantity(q.amount, q.unit);
    });
  }

  @@qu_seal(«name») {
    return this._run(() => {
      check(NAME, name, "register name");
      this._reg(name);
      if (this._sealed.has(name)) throw new Conflict(`register ${name} is sealed`);
      this._sealed.add(name);
    });
  }

  @@qu_unseal(«name») {
    return this._run(() => {
      check(NAME, name, "register name");
      this._reg(name);
      if (!this._sealed.has(name)) throw new Conflict(`register ${name} is not sealed`);
      this._sealed.delete(name);
    });
  }

  @@qu_record(«series, q») {
    return this._run(() => {
      check(NAME, series, "series name");
      checkQty(q);
      const d = this._unit(q.unit).dim;
      const log = this._series.get(series) || [];
      if (log.length > 0 && this._units.get(log[0].unit).dim !== d) throw new Mismatch(`series ${series} is not ${d}`);
      if (log.length >= MAX_READINGS) throw new Full(`series ${series} is full`);
      log.push(new Quantity(q.amount, q.unit));
      this._series.set(series, log);
      return log.length - 1;
    });
  }

  @@qu_readings(«series, start, limit») {
    return this._run(() => {
      check(NAME, series, "series name");
      if (!isInt(limit) || limit < 1 || limit > 100) throw new Invalid(`bad limit ${limit}`);
      if (!isInt(start)) throw new Invalid(`bad start ${start}`);
      const log = this._seriesOf(series);
      if (start < 0 || start > log.length) throw new Invalid(`bad start ${start}`);
      return log.slice(start, start + limit).map((q) => new Quantity(q.amount, q.unit));
    });
  }

  @@qu_series_length(«series») {
    return this._run(() => this._seriesOf(series).length);
  }

  @@qu_truncate(«series, length») {
    return this._run(() => {
      check(NAME, series, "series name");
      if (!isInt(length)) throw new Invalid(`bad length ${length}`);
      const log = this._seriesOf(series);
      if (length < 0 || length > log.length) throw new Invalid(`bad length ${length}`);
      log.length = length;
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
  connect, Quantity, LibError, Invalid, NotFound, Conflict, Denied, Busy, Mismatch, Inexact, Insufficient, Overflow, Full,
};
