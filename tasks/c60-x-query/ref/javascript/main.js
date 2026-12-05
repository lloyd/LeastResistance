"use strict";

const fs = require("fs");
const liftlog = require("./liftlog");
const kvtape = require("./kvtape");

const TAPE = "lift";
const SCAN = 100;
const PAGE = 50;
const SET_BATCH = 20;
const EX_BATCH = 50;
const LAST_DAY = 100000;

const KEYWORDS = new Set(["select", "from", "where", "group", "by", "order", "asc", "desc", "limit", "and", "or",
  "not", "count", "sum", "min", "max", "avg", "workouts", "lifts"]);
const COMPARE = new Set(["=", "!=", "<", "<=", ">", ">="]);
const ATTRS = {
  workouts: { athlete: "name", workout: "int", day: "int", sets: "int", reps: "int", volume: "int", top: "int" },
  lifts: { athlete: "name", workout: "int", day: "int", exercise: "name", sets: "int", reps: "int", volume: "int",
    top: "int" },
};

const isDigit = (ch) => ch >= "0" && ch <= "9";
const isWordStart = (ch) => (ch >= "a" && ch <= "z") || ch === "_";
const isWordChar = (ch) => isWordStart(ch) || isDigit(ch);

// Strings and numbers both order with < and >; keys are ASCII, so this is bytewise.
function cmp(a, b) {
  if (a < b) return -1;
  return a > b ? 1 : 0;
}

/** Calls liftlog with a token, riding out the rate limit and expiry. */
class Session {
  constructor(client, handle, password) {
    this.client = client;
    this.handle = handle;
    this.password = password;
    this.token = client.@@ll_login(«handle, password»);
  }

  call(fn) {
    for (;;) {
      try {
        return fn(this.client, this.token);
      } catch (e) {
        if (e instanceof liftlog.RateLimited) {
          const ticks = this.call((c, t) => c.@@ll_retry_after(«t»));
          if (ticks > 0) this.call((c, t) => c.@@ll_wait(«t, ticks»));
        } else if (e instanceof liftlog.Expired) {
          this.token = this.client.@@ll_login(«this.handle, this.password»);
        } else {
          throw e;
        }
      }
    }
  }
}

function chunks(xs, n) {
  const out = [];
  for (let i = 0; i < xs.length; i += n) out.push(xs.slice(i, i + n));
  return out;
}

/** The tape and a copy of its live keys. */
class Index {
  constructor(store) {
    this.store = store;
    this.session = null;
    this.keys = new Map();
    let after = "";
    for (;;) {
      let got;
      try {
        got = store.@@scan(«TAPE, "", after, SCAN»);
      } catch (e) {
        if (!(e instanceof kvtape.NotFound)) throw e;
        store.@@create(«TAPE»);
        return;
      }
      for (const [k, v] of got) this.keys.set(k, v);
      if (got.length < SCAN) return;
      after = got[got.length - 1][0];
    }
  }

  tracked() {
    const out = [];
    for (const [k, v] of this.keys) if (k.startsWith("ath:")) out.push([k.slice(4), v]);
    return out.sort((a, b) => cmp(a[0], b[0]));
  }

  workoutsOf(athlete) {
    const out = [];
    for (const [k, v] of this.keys) if (k.startsWith("w:") && v === athlete) out.push(Number(k.slice(2)));
    return out;
  }

  forgetWorkout(want, w) {
    const prefix = `l:${w}:`;
    for (const k of [`w:${w}`, `d:${w}`, `n:${w}`]) want.delete(k);
    for (const k of this.keys.keys()) if (k.startsWith(prefix)) want.delete(k);
  }

  /** Makes the tape hold want, writing only what differs, in key order. */
  write(want) {
    const all = [...new Set([...this.keys.keys(), ...want.keys()])].sort(cmp);
    let writes = 0;
    for (const k of all) {
      if (!want.has(k)) {
        this.store.@@remove(«TAPE, k»);
        writes++;
      } else if (this.keys.get(k) !== want.get(k)) {
        this.store.@@put(«TAPE, k, want.get(k)»);
        writes++;
      }
    }
    this.keys = want;
    return writes;
  }

  track(handle) {
    if (this.keys.has(`ath:${handle}`)) return [`track ${handle}: already tracked`];
    let athlete;
    try {
      athlete = this.session.call((c, t) => c.@@ll_athlete_find(«t, handle»));
    } catch (e) {
      if (!(e instanceof liftlog.LibError)) throw e;
      return [`track ${handle}: ${e.code}`];
    }
    const want = new Map(this.keys);
    want.set(`ath:${handle}`, athlete.id);
    this.write(want);
    return [`track ${handle}: tracked as ${athlete.id}`];
  }

  untrack(handle) {
    const key = `ath:${handle}`;
    if (!this.keys.has(key)) return [`untrack ${handle}: not tracked`];
    const want = new Map(this.keys);
    const gone = this.workoutsOf(this.keys.get(key));
    for (const w of gone) this.forgetWorkout(want, w);
    want.delete(key);
    this.write(want);
    return [`untrack ${handle}: removed ${gone.length} workouts`];
  }

  listWorkouts(athlete) {
    const items = [];
    let cursor = "";
    for (;;) {
      const at = cursor;
      const [got, next] = this.session.call((c, t) => c.@@ll_workouts_list(«t, athlete, 0, LAST_DAY, at, PAGE»));
      items.push(...got);
      if (!next) return items;
      cursor = next;
    }
  }

  refresh() {
    const out = [];
    const want = new Map(this.keys);
    const read = [];
    for (const [handle, athlete] of this.tracked()) {
      let listed;
      try {
        listed = this.listWorkouts(athlete);
      } catch (e) {
        if (!(e instanceof liftlog.LibError)) throw e;
        out.push(`refresh ${handle}: ${e.code}`);
        continue;
      }
      const indexed = new Set(this.workoutsOf(athlete));
      const seen = new Set(listed.map((w) => w.id));
      let fresh = 0;
      let changed = 0;
      let gone = 0;
      let kept = 0;
      for (const w of indexed) {
        if (!seen.has(w)) {
          gone++;
          this.forgetWorkout(want, w);
        }
      }
      for (const w of listed) {
        if (indexed.has(w.id)) {
          if (this.keys.get(`d:${w.id}`) === w.day && this.keys.get(`n:${w.id}`) === w.sets) {
            kept++;
            continue;
          }
          changed++;
        } else {
          fresh++;
        }
        this.forgetWorkout(want, w.id);
        want.set(`w:${w.id}`, athlete);
        want.set(`d:${w.id}`, w.day);
        want.set(`n:${w.id}`, w.sets);
        if (w.sets > 0) read.push(w.id);
      }
      out.push(`refresh ${handle}: ${fresh} new, ${changed} changed, ${gone} gone, ${kept} kept`);
    }
    const sets = [];
    for (const ids of chunks(read.sort((a, b) => a - b), SET_BATCH)) {
      sets.push(...this.session.call((c, t) => c.@@ll_sets_for_workouts(«t, ids»)));
    }
    const known = new Set();
    for (const [k, v] of this.keys) if (k.startsWith("ex:")) known.add(v);
    const unknown = [...new Set(sets.map((x) => x.exercise))].filter((e) => !known.has(e)).sort((a, b) => a - b);
    for (const ids of chunks(unknown, EX_BATCH)) {
      for (const e of this.session.call((c, t) => c.@@ll_exercises_get_many(«t, ids»))) want.set(`ex:${e.name}`, e.id);
    }
    for (const x of sets) {
      const base = `l:${x.workout}:${x.exercise}:`;
      want.set(base + "s", (want.get(base + "s") || 0) + 1);
      want.set(base + "r", (want.get(base + "r") || 0) + x.reps);
      want.set(base + "v", (want.get(base + "v") || 0) + x.grams * x.reps);
      want.set(base + "t", Math.max(want.get(base + "t") || 0, x.grams));
    }
    out.push(`refresh: ${this.write(want)} writes`);
    return out;
  }

  tables() {
    const handles = new Map();
    const names = new Map();
    for (const [k, v] of this.keys) {
      if (k.startsWith("ath:")) handles.set(v, k.slice(4));
      if (k.startsWith("ex:")) names.set(v, k.slice(3));
    }
    const workouts = new Map();
    for (const [k, v] of this.keys) {
      if (!k.startsWith("w:")) continue;
      const w = Number(k.slice(2));
      workouts.set(w, { athlete: handles.get(v), workout: w, day: this.keys.get(`d:${w}`),
        sets: this.keys.get(`n:${w}`), reps: 0, volume: 0, top: 0 });
    }
    const field = { s: "sets", r: "reps", v: "volume", t: "top" };
    const lifts = new Map();
    for (const [k, v] of this.keys) {
      if (!k.startsWith("l:")) continue;
      const [, ws, es, f] = k.split(":");
      const w = Number(ws);
      const e = Number(es);
      const id = `${w}:${e}`;
      if (!lifts.has(id)) {
        const owner = workouts.get(w);
        lifts.set(id, { athlete: owner.athlete, workout: w, day: owner.day, exercise: names.get(e), exerciseId: e });
      }
      lifts.get(id)[field[f]] = v;
    }
    for (const row of lifts.values()) {
      const owner = workouts.get(row.workout);
      owner.reps += row.reps;
      owner.volume += row.volume;
      owner.top = Math.max(owner.top, row.top);
    }
    return {
      workouts: [...workouts.values()].sort((a, b) => a.workout - b.workout),
      lifts: [...lifts.values()].sort((a, b) => a.workout - b.workout || a.exerciseId - b.exerciseId),
    };
  }
}

class QueryError extends Error {
  constructor(col, problem) {
    super(`error at ${col}: ${problem}`);
  }
}

function tokenize(line) {
  const toks = [];
  const n = line.length;
  let i = 0;
  while (i < n) {
    const ch = line[i];
    if (ch === " ") {
      i++;
      continue;
    }
    let j = i + 1;
    let kind;
    if (isDigit(ch)) {
      while (j < n && isDigit(line[j])) j++;
      if (j - i > 15) throw new QueryError(i + 1, "bad token");
      kind = "int";
    } else if (isWordStart(ch)) {
      while (j < n && isWordChar(line[j])) j++;
      kind = KEYWORDS.has(line.slice(i, j)) ? "kw" : "ident";
    } else if (ch === "'") {
      while (j < n && isWordChar(line[j])) j++;
      if (j >= n || line[j] !== "'" || j - i < 2 || j - i > 25) throw new QueryError(i + 1, "bad token");
      j++;
      kind = "name";
    } else if (["!=", "<=", ">="].includes(line.slice(i, i + 2))) {
      j = i + 2;
      kind = "sym";
    } else if (",()*+-/%=<>".includes(ch)) {
      kind = "sym";
    } else {
      throw new QueryError(i + 1, "bad token");
    }
    toks.push({ kind, text: line.slice(i, j), col: i + 1 });
    i = j;
  }
  toks.push({ kind: "end", text: "end", col: n + 1 });
  return toks;
}

/** Recursive descent. The grammar needs one token of lookahead, so the first
 * token no rule accepts is the first one no query can continue with. */
class Parser {
  constructor(toks) {
    this.toks = toks;
    this.pos = 0;
  }

  current() {
    return this.toks[this.pos];
  }

  at(...texts) {
    const t = this.current();
    return (t.kind === "kw" || t.kind === "sym") && texts.includes(t.text);
  }

  advance() {
    return this.toks[this.pos++];
  }

  fail() {
    const t = this.current();
    throw new QueryError(t.col, `unexpected ${t.text}`);
  }

  expect(text) {
    if (!this.at(text)) this.fail();
    return this.advance();
  }

  commaList(item) {
    const items = [item()];
    while (this.at(",")) {
      this.advance();
      items.push(item());
    }
    return items;
  }

  query() {
    this.expect("select");
    const q = { items: this.commaList(() => this.expr()), where: null, whereCol: 0, group: [], order: [], limit: -1 };
    this.expect("from");
    if (!this.at("workouts", "lifts")) this.fail();
    q.table = this.advance().text;
    if (this.at("where")) {
      q.whereCol = this.advance().col;
      q.where = this.expr();
    }
    if (this.at("group")) {
      this.advance();
      this.expect("by");
      q.group = this.commaList(() => {
        if (this.current().kind !== "ident") this.fail();
        return this.advance();
      });
    }
    if (this.at("order")) {
      this.advance();
      this.expect("by");
      q.order = this.commaList(() => {
        const e = this.expr();
        let desc = false;
        if (this.at("asc", "desc")) desc = this.advance().text === "desc";
        return { e, desc };
      });
    }
    if (this.at("limit")) {
      this.advance();
      if (this.current().kind !== "int") this.fail();
      q.limit = Number(this.advance().text);
    }
    if (this.current().kind !== "end") this.fail();
    return q;
  }

  chain(operand, ...ops) {
    let left = operand();
    while (this.at(...ops)) {
      const t = this.advance();
      left = { k: "bin", op: t.text, l: left, r: operand(), col: t.col };
    }
    return left;
  }

  expr() {
    return this.chain(() => this.conj(), "or");
  }

  conj() {
    return this.chain(() => this.neg(), "and");
  }

  neg() {
    if (this.at("not")) {
      const col = this.advance().col;
      return { k: "not", e: this.neg(), col };
    }
    const sum = () => this.chain(() => this.term(), "+", "-");
    const left = sum();
    if (!this.at(...COMPARE)) return left;
    const t = this.advance();
    return { k: "bin", op: t.text, l: left, r: sum(), col: t.col };
  }

  term() {
    return this.chain(() => this.unary(), "*", "/", "%");
  }

  unary() {
    const t = this.current();
    if (this.at("-")) {
      this.advance();
      return { k: "minus", e: this.unary(), col: t.col };
    }
    if (t.kind === "int") {
      this.advance();
      return { k: "int", v: Number(t.text), col: t.col };
    }
    if (t.kind === "name") {
      this.advance();
      return { k: "name", v: t.text.slice(1, -1), col: t.col };
    }
    if (t.kind === "ident") {
      this.advance();
      return { k: "attr", name: t.text, col: t.col };
    }
    if (this.at("(")) {
      this.advance();
      const e = this.expr();
      this.expect(")");
      return e;
    }
    if (this.at("count")) {
      this.advance();
      this.expect("(");
      this.expect("*");
      this.expect(")");
      return { k: "agg", fn: "count", e: null, col: t.col };
    }
    if (this.at("sum", "min", "max", "avg")) {
      this.advance();
      this.expect("(");
      const e = this.expr();
      this.expect(")");
      return { k: "agg", fn: t.text, e, col: t.col };
    }
    return this.fail();
  }
}

function hasAggregate(e) {
  if (e.k === "agg") return true;
  if (e.k === "bin") return hasAggregate(e.l) || hasAggregate(e.r);
  if (e.k === "minus" || e.k === "not") return hasAggregate(e.e);
  return false;
}

/** Throws the first problem; returns whether the query is aggregated. */
function check(q) {
  const attrs = ATTRS[q.table];
  const grouped = new Set(q.group.map((g) => g.text));
  const aggregated = q.group.length > 0 || q.items.some(hasAggregate);

  const typed = (e, clause, inside) => {
    switch (e.k) {
      case "int":
      case "name":
        return e.k;
      case "attr":
        if (!Object.hasOwn(attrs, e.name)) throw new QueryError(e.col, `unknown attribute ${e.name}`);
        if (aggregated && clause !== "where" && !inside && !grouped.has(e.name)) {
          throw new QueryError(e.col, `ungrouped attribute ${e.name}`);
        }
        return attrs[e.name];
      case "agg": {
        const t = e.e ? typed(e.e, clause, true) : "int";
        if (inside || clause === "where" || (clause === "order" && !aggregated)) {
          throw new QueryError(e.col, "misplaced aggregate");
        }
        if (t !== "int") throw new QueryError(e.col, "type mismatch");
        return "int";
      }
      case "minus":
      case "not":
        if (typed(e.e, clause, inside) !== "int") throw new QueryError(e.col, "type mismatch");
        return "int";
      default: {
        const a = typed(e.l, clause, inside);
        const b = typed(e.r, clause, inside);
        const bad = COMPARE.has(e.op) ? a !== b : a !== "int" || b !== "int";
        if (bad) throw new QueryError(e.col, "type mismatch");
        return "int";
      }
    }
  };

  for (const e of q.items) typed(e, "select", false);
  if (q.where && typed(q.where, "where", false) !== "int") throw new QueryError(q.whereCol, "type mismatch");
  for (const g of q.group) if (!Object.hasOwn(attrs, g.text)) throw new QueryError(g.col, `unknown attribute ${g.text}`);
  for (const o of q.order) typed(o.e, "order", false);
  return aggregated;
}

// Doubles divide exactly enough: every operand stays below 2^50.
function divide(a, b) {
  return b === 0 ? 0 : Math.trunc(a / b);
}

function evaluate(e, row, group) {
  switch (e.k) {
    case "int":
    case "name":
      return e.v;
    case "attr":
      return row[e.name];
    case "agg": {
      if (e.fn === "count") return group.length;
      if (group.length === 0) return 0;
      const values = group.map((r) => evaluate(e.e, r, null));
      if (e.fn === "min") return values.reduce((a, b) => Math.min(a, b));
      if (e.fn === "max") return values.reduce((a, b) => Math.max(a, b));
      const total = values.reduce((a, b) => a + b, 0);
      if (e.fn === "sum") return total;
      const n = values.length;
      let q = divide(total, n);
      if (2 * Math.abs(total - q * n) >= n) q += total > 0 ? 1 : -1;
      return q;
    }
    case "minus":
      return -evaluate(e.e, row, group);
    case "not":
      return evaluate(e.e, row, group) === 0 ? 1 : 0;
    default:
      break;
  }
  const a = evaluate(e.l, row, group);
  const b = evaluate(e.r, row, group);
  switch (e.op) {
    case "and": return a !== 0 && b !== 0 ? 1 : 0;
    case "or": return a !== 0 || b !== 0 ? 1 : 0;
    case "=": return a === b ? 1 : 0;
    case "!=": return a !== b ? 1 : 0;
    case "<": return a < b ? 1 : 0;
    case "<=": return a <= b ? 1 : 0;
    case ">": return a > b ? 1 : 0;
    case ">=": return a >= b ? 1 : 0;
    case "+": return a + b;
    case "-": return a - b;
    case "*": return a * b;
    case "/": return divide(a, b);
    default: return b === 0 ? 0 : a % b;
  }
}

function answer(line, tables) {
  let q;
  let aggregated;
  try {
    q = new Parser(tokenize(line)).query();
    aggregated = check(q);
  } catch (e) {
    if (!(e instanceof QueryError)) throw e;
    return [e.message];
  }
  const rows = tables[q.table].filter((r) => q.where === null || evaluate(q.where, r, null) !== 0);
  let units;
  if (!aggregated) {
    units = rows.map((r) => [r, null]);
  } else if (q.group.length === 0) {
    units = [[null, rows]];
  } else {
    const groups = new Map();
    for (const r of rows) {
      const values = q.group.map((g) => r[g.text]);
      const id = JSON.stringify(values);
      if (!groups.has(id)) groups.set(id, { values, rows: [] });
      groups.get(id).rows.push(r);
    }
    const sorted = [...groups.values()].sort((a, b) => {
      for (let i = 0; i < a.values.length; i++) {
        const c = cmp(a.values[i], b.values[i]);
        if (c !== 0) return c;
      }
      return 0;
    });
    units = sorted.map((g) => [g.rows[0], g.rows]);
  }
  let result = units.map(([row, group]) => ({
    values: q.items.map((e) => evaluate(e, row, group)),
    keys: q.order.map((o) => evaluate(o.e, row, group)),
  }));
  result.sort((a, b) => {
    for (let i = 0; i < q.order.length; i++) {
      const c = cmp(a.keys[i], b.keys[i]);
      if (c !== 0) return q.order[i].desc ? -c : c;
    }
    return 0;
  });
  if (q.limit >= 0) result = result.slice(0, q.limit);
  return [`rows ${result.length}`, ...result.map((r) => r.values.join(" "))];
}

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n").filter((l) => l.length > 0);
  const [, handle, password] = lines[0].split(" ");
  const index = new Index(kvtape.connect());
  try {
    index.session = new Session(liftlog.connect(), handle, password);
  } catch (e) {
    if (!(e instanceof liftlog.Denied)) throw e;
    process.stdout.write("login denied\n");
    return;
  }
  const out = [];
  let tables = null;
  for (const line of lines.slice(1)) {
    const words = line.split(" ");
    if (words[0] === "track") {
      out.push(...index.track(words[1]));
    } else if (words[0] === "untrack") {
      out.push(...index.untrack(words[1]));
    } else if (words[0] === "refresh") {
      out.push(...index.refresh());
    } else {
      if (tables === null) tables = index.tables();
      out.push(...answer(line, tables));
      continue;
    }
    tables = null;
  }
  process.stdout.write(out.map((l) => l + "\n").join(""));
}

main();
