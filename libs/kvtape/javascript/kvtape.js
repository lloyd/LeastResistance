"use strict";
// kvtape: named append-only key-value tapes. See kvtape.md.
const fs = require("fs");

const FIXTURE = "kvtape_fixture.txt";
const STATE = "kvtape_state.txt";
const NAME = /^[a-z0-9_]{1,16}$/;
const KEY = /^[a-z0-9_.:-]{1,32}$/;
const LIMIT = 2 ** 53;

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

function parse(text) {
  const tapes = new Map();
  let cur = null;
  for (const line of text.split("\n")) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length === 0) continue;
    if (f[0] === "tape") {
      if (!tapes.has(f[1])) tapes.set(f[1], []);
      cur = tapes.get(f[1]);
    } else if (f[0] === "put") {
      cur.push([f[1], Number(f[2])]);
    } else if (f[0] === "del") {
      cur.push([f[1], null]);
    }
  }
  return tapes;
}

function live(log) {
  const m = new Map();
  for (const [k, v] of log) {
    if (v === null) m.delete(k);
    else m.set(k, v);
  }
  return m;
}

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

class Client {
  constructor(text, save) {
    this._tapes = parse(text);
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    let out = "";
    for (const name of [...this._tapes.keys()].sort(cmp)) {
      out += `tape ${name}\n`;
      for (const [k, v] of this._tapes.get(name)) out += v === null ? `del ${k}\n` : `put ${k} ${v}\n`;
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

  _tape(tape) {
    if (typeof tape !== "string" || !NAME.test(tape)) throw new Invalid(`bad tape name ${tape}`);
    if (!this._tapes.has(tape)) throw new NotFound(`no tape ${tape}`);
    return this._tapes.get(tape);
  }

  static _key(key) {
    if (typeof key !== "string" || !KEY.test(key)) throw new Invalid(`bad key ${key}`);
  }

  @@create(«tape») {
    return this._run(() => {
      if (typeof tape !== "string" || !NAME.test(tape)) throw new Invalid(`bad tape name ${tape}`);
      if (this._tapes.has(tape)) throw new Conflict(`tape ${tape} exists`);
      this._tapes.set(tape, []);
    });
  }

  @@open(«tape») {
    return this._run(() => {
      this._tape(tape);
    });
  }

  @@put(«tape, key, value») {
    return this._run(() => {
      Client._key(key);
      const log = this._tape(tape);
      if (!Number.isSafeInteger(value) || Math.abs(value) >= LIMIT) throw new Invalid(`bad value ${value}`);
      log.push([key, value]);
      return log.length - 1;
    });
  }

  @@get(«tape, key») {
    return this._run(() => {
      Client._key(key);
      const m = live(this._tape(tape));
      if (!m.has(key)) throw new NotFound(`no key ${key}`);
      return m.get(key);
    });
  }

  @@remove(«tape, key») {
    return this._run(() => {
      Client._key(key);
      const log = this._tape(tape);
      if (!live(log).has(key)) throw new NotFound(`no key ${key}`);
      log.push([key, null]);
      return log.length - 1;
    });
  }

  @@contains(«tape, key») {
    return this._run(() => {
      Client._key(key);
      return live(this._tape(tape)).has(key);
    });
  }

  @@size(«tape») {
    return this._run(() => live(this._tape(tape)).size);
  }

  @@records(«tape») {
    return this._run(() => this._tape(tape).length);
  }

  @@scan(«tape, prefix, after, limit») {
    return this._run(() => {
      const log = this._tape(tape);
      if (!Number.isInteger(limit) || limit < 1 || limit > 100) throw new Invalid(`bad limit ${limit}`);
      const m = live(log);
      const keys = [...m.keys()].filter((k) => k.startsWith(prefix) && k > after).sort(cmp);
      return keys.slice(0, limit).map((k) => [k, m.get(k)]);
    });
  }

  @@compact(«tape») {
    return this._run(() => {
      const log = this._tape(tape);
      const m = live(log);
      const last = new Map();
      log.forEach(([k, v], i) => {
        if (v !== null) last.set(k, i);
      });
      const keep = [...m.keys()].sort((a, b) => last.get(a) - last.get(b));
      const dropped = log.length - keep.length;
      log.splice(0, log.length, ...keep.map((k) => [k, m.get(k)]));
      return dropped;
    });
  }

  @@mark(«tape») {
    return this._run(() => this._tape(tape).length);
  }

  @@rewind(«tape, offset») {
    return this._run(() => {
      const log = this._tape(tape);
      if (!Number.isInteger(offset) || offset < 0 || offset > log.length) throw new Invalid(`bad offset ${offset}`);
      log.length = offset;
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

module.exports = { connect, LibError, Invalid, NotFound, Conflict };
