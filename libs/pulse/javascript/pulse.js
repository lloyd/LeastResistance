"use strict";
// pulse: event streams on a virtual clock. See pulse.md.
const fs = require("fs");

const FIXTURE = "pulse_fixture.txt";
const STATE = "pulse_state.txt";
const NAME = /^[a-z0-9_]{1,16}$/;
const LIM = 1e12;
const MAX = 100;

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
class Retryable extends LibError { constructor(m) { super("retryable", m); } }

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const isInt = (v) => Number.isSafeInteger(v);
const clamp = (v) => Math.max(-LIM, Math.min(LIM, v));

function stream(kind, parents, a = 0, b = 0, emitted = 0) {
  // Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value.
  return { kind, parents, a, b, emitted, c: 0, d: 0 };
}

function newSub(target) {
  return { stream: target, cb: null, pending: [], dead: [], backlog: [], stall: 0 };
}

function insert(list, ev) {
  let i = list.length;
  while (i > 0 && list[i - 1].id > ev.id) i--;
  list.splice(i, 0, ev);
}

function page(list, after, limit) {
  if (!isInt(limit) || limit < 1 || limit > 100) throw new Invalid(`bad limit ${limit}`);
  return list.filter((e) => e.id > after).slice(0, limit);
}

class Client {
  constructor(text, save) {
    this._clock = 0;
    this._nextEvent = 1;
    this._nextSub = 1;
    this._streams = new Map();
    this._subs = new Map();
    this._jam = new Map();
    this._schedule = [];
    this._save = save;
    this._calls = 0;
    this._busy = false;
    this._emits = 0;
    this._parse(text);
  }

  _parse(text) {
    for (const line of text.split("\n")) {
      const f = line.split(/\s+/).filter(Boolean);
      if (f.length === 0) continue;
      const k = f[0];
      const n = (i) => Number(f[i]);
      if (k === "clock") this._clock = n(1);
      else if (k === "next_event") this._nextEvent = n(1);
      else if (k === "next_sub") this._nextSub = n(1);
      else if (k === "stream") {
        const kind = f[2];
        let s;
        if (kind === "source") s = stream(kind, [], 0, 0, n(3));
        else if (kind === "merge") s = stream(kind, [f[4], f[5]], 0, 0, n(3));
        else {
          s = stream(kind, [f[4]], n(5), kind === "map" || kind === "filter" ? n(6) : 0, n(3));
          if (kind === "window" || kind === "debounce") {
            s.c = n(6);
            s.d = n(7);
          }
        }
        this._streams.set(f[1], s);
      } else if (k === "at") this._schedule.push({ tick: n(1), source: f[2], value: n(3) });
      else if (k === "jam") this._jam.set(f[1], n(2));
      else if (k === "sub") this._subs.set(n(1), newSub(f[2]));
      else if (k === "stall") this._subs.get(n(1)).stall = n(2);
      else if (k === "pending" || k === "dead" || k === "backlog") {
        this._subs.get(n(1))[k].push({ id: n(2), tick: n(3), value: n(4) });
      }
    }
    this._schedule.sort((x, y) => x.tick - y.tick || cmp(x.source, y.source));
    for (const sub of this._subs.values()) {
      for (const k of ["pending", "dead", "backlog"]) sub[k].sort((x, y) => x.id - y.id);
    }
  }

  _dump() {
    const out = [`clock ${this._clock}`, `next_event ${this._nextEvent}`, `next_sub ${this._nextSub}`];
    for (const name of [...this._streams.keys()].sort(cmp)) {
      const s = this._streams.get(name);
      let line = `stream ${name} ${s.kind} ${s.emitted}`;
      if (s.kind === "map" || s.kind === "filter") line += ` ${s.parents[0]} ${s.a} ${s.b}`;
      else if (s.kind === "window" || s.kind === "debounce") line += ` ${s.parents[0]} ${s.a} ${s.c} ${s.d}`;
      else if (s.kind === "merge") line += ` ${s.parents[0]} ${s.parents[1]}`;
      out.push(line);
    }
    for (const name of [...this._jam.keys()].sort(cmp)) {
      if (this._jam.get(name) > 0) out.push(`jam ${name} ${this._jam.get(name)}`);
    }
    for (const e of this._schedule) out.push(`at ${e.tick} ${e.source} ${e.value}`);
    for (const id of [...this._subs.keys()].sort((x, y) => x - y)) {
      const sub = this._subs.get(id);
      out.push(`sub ${id} ${sub.stream}`);
      if (sub.stall > 0) out.push(`stall ${id} ${sub.stall}`);
      for (const k of ["pending", "dead", "backlog"]) {
        for (const e of sub[k]) out.push(`${k} ${id} ${e.id} ${e.tick} ${e.value}`);
      }
    }
    return out.map((l) => l + "\n").join("");
  }

  _run(fn) {
    this._calls++;
    try {
      if (this._busy) throw new Conflict("called from inside a callback");
      return fn();
    } finally {
      if (this._save && !this._busy) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  static _name(name) {
    if (typeof name !== "string" || !NAME.test(name)) throw new Invalid(`bad stream name ${name}`);
  }

  _stream(name) {
    Client._name(name);
    if (!this._streams.has(name)) throw new NotFound(`no stream ${name}`);
    return this._streams.get(name);
  }

  _source(name) {
    const s = this._stream(name);
    if (s.kind !== "source") throw new Invalid(`${name} is not a source`);
    return s;
  }

  _sub(id) {
    if (!this._subs.has(id)) throw new NotFound(`no subscription ${id}`);
    return this._subs.get(id);
  }

  static _value(v) {
    if (!isInt(v) || v < -LIM || v > LIM) throw new Invalid(`bad value ${v}`);
  }

  _callBack(sub, ev) {
    this._busy = true;
    let ok;
    try {
      ok = sub.cb({ id: ev.id, tick: ev.tick, value: ev.value }) === true;
    } finally {
      this._busy = false;
    }
    insert(ok ? sub.pending : sub.dead, ev);
    return ok;
  }

  _children(name) {
    return [...this._streams.keys()].filter((n) => this._streams.get(n).parents.includes(name)).sort(cmp);
  }

  _emit(name, value) {
    const s = this._streams.get(name);
    const ev = { id: this._nextEvent, tick: this._clock, value };
    this._nextEvent++;
    s.emitted++;
    this._emits++;
    for (const id of [...this._subs.keys()].sort((x, y) => x - y)) {
      const sub = this._subs.get(id);
      if (sub.stream !== name) continue;
      if (sub.cb === null) sub.backlog.push(ev);
      else this._callBack(sub, ev);
    }
    for (const child of this._children(name)) this._feed(child, value);
  }

  _feed(name, v) {
    const s = this._streams.get(name);
    if (s.kind === "map") {
      this._emit(name, clamp(v * s.a + s.b));
    } else if (s.kind === "filter") {
      if ((((v % s.a) + s.a) % s.a) === s.b) this._emit(name, v);
    } else if (s.kind === "window") {
      s.c++;
      s.d += v;
      if (s.c === s.a) {
        const total = clamp(s.d);
        s.c = 0;
        s.d = 0;
        this._emit(name, total);
      }
    } else if (s.kind === "debounce") {
      s.c = this._clock + s.a;
      s.d = v;
    } else {
      this._emit(name, v);
    }
  }

  _due() {
    let best = null;
    for (const s of this._streams.values()) {
      if (s.kind === "debounce" && s.c > 0 && (best === null || s.c < best)) best = s.c;
    }
    if (this._schedule.length > 0 && (best === null || this._schedule[0].tick < best)) best = this._schedule[0].tick;
    return best;
  }

  _runTo(target) {
    this._emits = 0;
    for (;;) {
      const t = this._due();
      if (t === null || t > target) break;
      this._clock = t;
      const names = [...this._streams.keys()].filter((n) => this._streams.get(n).kind === "debounce").sort(cmp);
      for (const name of names) {
        const s = this._streams.get(name);
        if (s.c === t) {
          const v = s.d;
          s.c = 0;
          s.d = 0;
          this._emit(name, v);
        }
      }
      while (this._schedule.length > 0 && this._schedule[0].tick === t) {
        const e = this._schedule.shift();
        this._emit(e.source, e.value);
      }
    }
    this._clock = target;
    return this._emits;
  }

  @@pu_now() {
    return this._run(() => this._clock);
  }

  @@pu_advance(«ticks») {
    return this._run(() => {
      if (!isInt(ticks) || ticks < 0 || this._clock + ticks > LIM) throw new Invalid(`bad ticks ${ticks}`);
      return this._runTo(this._clock + ticks);
    });
  }

  @@pu_advance_to(«tick») {
    return this._run(() => {
      if (!isInt(tick) || tick < this._clock || tick > LIM) throw new Invalid(`bad tick ${tick}`);
      return this._runTo(tick);
    });
  }

  @@pu_next_due() {
    return this._run(() => {
      const t = this._due();
      if (t === null) throw new NotFound("nothing is due");
      return t;
    });
  }

  @@pu_open_source(«name») {
    return this._run(() => {
      Client._name(name);
      if (this._streams.has(name)) throw new Conflict(`stream ${name} exists`);
      if (this._streams.size >= MAX) throw new Conflict("too many streams");
      this._streams.set(name, stream("source", []));
    });
  }

  @@pu_publish(«source, value») {
    return this._run(() => {
      this._source(source);
      Client._value(value);
      if ((this._jam.get(source) || 0) > 0) {
        this._jam.set(source, this._jam.get(source) - 1);
        throw new Retryable(`source ${source} is jammed`);
      }
      const id = this._nextEvent;
      this._emit(source, value);
      return id;
    });
  }

  @@pu_schedule(«source, tick, value») {
    return this._run(() => {
      this._source(source);
      if (!isInt(tick) || tick <= this._clock || tick > LIM) throw new Invalid(`bad tick ${tick}`);
      Client._value(value);
      let i = this._schedule.length;
      while (i > 0) {
        const e = this._schedule[i - 1];
        if (e.tick < tick || (e.tick === tick && e.source <= source)) break;
        i--;
      }
      this._schedule.splice(i, 0, { tick, source, value });
    });
  }

  @@pu_scheduled(«source, start, limit») {
    return this._run(() => {
      this._source(source);
      if (!isInt(start) || start < 0) throw new Invalid(`bad start ${start}`);
      if (!isInt(limit) || limit < 1 || limit > 100) throw new Invalid(`bad limit ${limit}`);
      const mine = this._schedule.filter((e) => e.source === source).map((e) => [e.tick, e.value]);
      return mine.slice(start, start + limit);
    });
  }

  @@pu_cancel_scheduled(«source, tick») {
    return this._run(() => {
      this._source(source);
      const before = this._schedule.length;
      this._schedule = this._schedule.filter((e) => !(e.source === source && e.tick === tick));
      return before - this._schedule.length;
    });
  }

  _derive(name, parents, kind, check, a = 0, b = 0) {
    Client._name(name);
    for (const p of parents) Client._name(p);
    for (const p of parents) this._stream(p);
    if (this._streams.has(name)) throw new Conflict(`stream ${name} exists`);
    check();
    if (this._streams.size >= MAX) throw new Conflict("too many streams");
    this._streams.set(name, stream(kind, [...parents], a, b));
  }

  @@pu_map(«name, parent, factor, offset») {
    return this._run(() => this._derive(name, [parent], "map", () => {
      if (!isInt(factor) || factor < -1000 || factor > 1000) throw new Invalid(`bad factor ${factor}`);
      Client._value(offset);
    }, factor, offset));
  }

  @@pu_filter(«name, parent, modulus, remainder») {
    return this._run(() => this._derive(name, [parent], "filter", () => {
      if (!isInt(modulus) || modulus < 1 || modulus > 1000) throw new Invalid(`bad modulus ${modulus}`);
      if (!isInt(remainder) || remainder < 0 || remainder >= modulus) throw new Invalid(`bad remainder ${remainder}`);
    }, modulus, remainder));
  }

  @@pu_window(«name, parent, size») {
    return this._run(() => this._derive(name, [parent], "window", () => {
      if (!isInt(size) || size < 1 || size > 100) throw new Invalid(`bad size ${size}`);
    }, size));
  }

  @@pu_debounce(«name, parent, quiet») {
    return this._run(() => this._derive(name, [parent], "debounce", () => {
      if (!isInt(quiet) || quiet < 1 || quiet > 1000) throw new Invalid(`bad quiet ${quiet}`);
    }, quiet));
  }

  @@pu_merge(«name, left, right») {
    return this._run(() => this._derive(name, [left, right], "merge", () => {
      if (left === right) throw new Invalid("a merge needs two different parents");
    }));
  }

  @@pu_streams() {
    return this._run(() => [...this._streams.keys()].sort(cmp));
  }

  @@pu_kind(«stream») {
    return this._run(() => this._stream(stream).kind);
  }

  @@pu_parents(«stream») {
    return this._run(() => [...this._stream(stream).parents]);
  }

  @@pu_children(«stream») {
    return this._run(() => {
      this._stream(stream);
      return this._children(stream);
    });
  }

  @@pu_emitted(«stream») {
    return this._run(() => this._stream(stream).emitted);
  }

  @@pu_drop_stream(«stream») {
    return this._run(() => {
      this._stream(stream);
      if (this._children(stream).length > 0) throw new Conflict(`streams are derived from ${stream}`);
      for (const sub of this._subs.values()) {
        if (sub.stream === stream) throw new Conflict(`${stream} has subscriptions`);
      }
      this._streams.delete(stream);
      this._jam.delete(stream);
      this._schedule = this._schedule.filter((e) => e.source !== stream);
    });
  }

  @@pu_subscribe(«stream, callback») {
    return this._run(() => {
      this._stream(stream);
      if (this._subs.size >= MAX) throw new Conflict("too many subscriptions");
      const id = this._nextSub++;
      const sub = newSub(stream);
      sub.cb = callback;
      this._subs.set(id, sub);
      return id;
    });
  }

  @@pu_unsubscribe(«sub») {
    return this._run(() => {
      const s = this._sub(sub);
      if (s.pending.length || s.dead.length || s.backlog.length) throw new Conflict(`subscription ${sub} still holds events`);
      this._subs.delete(sub);
    });
  }

  @@pu_attach(«sub, callback») {
    return this._run(() => {
      const s = this._sub(sub);
      if (s.cb !== null) throw new Conflict(`subscription ${sub} is attached`);
      s.cb = callback;
      const backlog = s.backlog;
      s.backlog = [];
      let n = 0;
      for (const ev of backlog) if (this._callBack(s, ev)) n++;
      return n;
    });
  }

  @@pu_detach(«sub») {
    return this._run(() => {
      const s = this._sub(sub);
      if (s.cb === null) throw new Conflict(`subscription ${sub} is detached`);
      s.cb = null;
    });
  }

  @@pu_subscriptions() {
    return this._run(() => [...this._subs.keys()].sort((x, y) => x - y));
  }

  @@pu_target(«sub») {
    return this._run(() => this._sub(sub).stream);
  }

  @@pu_attached(«sub») {
    return this._run(() => this._sub(sub).cb !== null);
  }

  @@pu_pending(«sub, after, limit») {
    return this._run(() => page(this._sub(sub).pending, after, limit).map((e) => ({ ...e })));
  }

  @@pu_ack(«sub, through») {
    return this._run(() => {
      const s = this._sub(sub);
      const before = s.pending.length;
      s.pending = s.pending.filter((e) => e.id > through);
      return before - s.pending.length;
    });
  }

  @@pu_nack(«sub, event») {
    return this._run(() => {
      const s = this._sub(sub);
      const i = s.pending.findIndex((e) => e.id === event);
      if (i < 0) throw new NotFound(`event ${event} is not pending`);
      const [ev] = s.pending.splice(i, 1);
      insert(s.dead, ev);
    });
  }

  @@pu_dead_letters(«sub, after, limit») {
    return this._run(() => page(this._sub(sub).dead, after, limit).map((e) => ({ ...e })));
  }

  @@pu_redrive(«sub») {
    return this._run(() => {
      const s = this._sub(sub);
      if (s.cb === null) throw new Conflict(`subscription ${sub} is detached`);
      if (s.stall > 0) {
        s.stall--;
        throw new Retryable(`subscription ${sub} is stalled`);
      }
      const dead = s.dead;
      s.dead = [];
      let n = 0;
      for (const ev of dead) if (this._callBack(s, ev)) n++;
      return n;
    });
  }

  @@pu_purge(«sub») {
    return this._run(() => {
      const s = this._sub(sub);
      const n = s.dead.length;
      s.dead = [];
      return n;
    });
  }

  @@pu_backlog(«sub, after, limit») {
    return this._run(() => page(this._sub(sub).backlog, after, limit).map((e) => ({ ...e })));
  }

  @@pu_skip_backlog(«sub») {
    return this._run(() => {
      const s = this._sub(sub);
      const n = s.backlog.length;
      s.backlog = [];
      return n;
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

module.exports = { connect, LibError, Invalid, NotFound, Conflict, Retryable };
