class LispError extends Error {}
class Sym {
  constructor(name) {
    this.name = name;
  }
}
class Pair {
  constructor(car, cdr) {
    this.car = car;
    this.cdr = cdr;
  }
}
class Lambda {
  constructor(params, body, env) {
    Object.assign(this, { params, body, env });
  }
}
class Builtin {
  constructor(fn, lo, hi = Infinity) {
    Object.assign(this, { fn, lo, hi });
  }
}
class Env {
  constructor(parent) {
    this.vars = new Map();
    this.parent = parent;
  }
  find(sym) {
    for (let e = this; e; e = e.parent) if (e.vars.has(sym)) return e;
    throw new LispError(`unbound symbol: ${sym.name}`);
  }
}

const NIL = { toString: () => "()" };
const symbols = new Map();
const sym = (name) => {
  if (!symbols.has(name)) symbols.set(name, new Sym(name));
  return symbols.get(name);
};
const [QUOTE, IF, DEFINE, SET, LAMBDA, LET, BEGIN] = ["quote", "if", "define", "set!", "lambda", "let", "begin"].map(sym);

const fromList = (items) => items.reduceRight((tail, x) => new Pair(x, tail), NIL);
function toList(x) {
  const out = [];
  for (; x instanceof Pair; x = x.cdr) out.push(x.car);
  return out;
}

function read(toks) {
  const t = toks.next().value;
  if (t === "(") {
    const items = [];
    for (let x; (x = read(toks)) !== undefined;) items.push(x);
    return fromList(items);
  }
  if (t === ")") return undefined;
  if (t === "'") return fromList([QUOTE, read(toks)]);
  if (/^-?[0-9]+$/.test(t)) return Number(t);
  if (t === "#t" || t === "#f") return t === "#t";
  return sym(t);
}

function show(x) {
  if (typeof x === "boolean") return x ? "#t" : "#f";
  if (x instanceof Sym) return x.name;
  if (x instanceof Lambda || x instanceof Builtin) return "#<procedure>";
  if (!(x instanceof Pair)) return String(x);
  const parts = [];
  for (; x instanceof Pair; x = x.cdr) parts.push(show(x.car));
  if (x !== NIL) parts.push(".", show(x));
  return `(${parts.join(" ")})`;
}

function ints(xs) {
  if (!xs.every((x) => typeof x === "number")) throw new LispError("type error");
  return xs;
}
function quotient(a, b) {
  ints([a, b]);
  if (b === 0) throw new LispError("division by zero");
  return Math.trunc(a / b) + 0;
}
function pair(x) {
  if (!(x instanceof Pair)) throw new LispError("type error");
  return x;
}

const GLOBAL = new Env(null);
for (const [name, b] of Object.entries({
  "+": new Builtin((...xs) => ints(xs).reduce((a, b) => a + b, 0), 0),
  "*": new Builtin((...xs) => ints(xs).reduce((a, b) => a * b, 1), 0),
  "-": new Builtin((...xs) => (ints(xs).length === 1 ? -xs[0] + 0 : xs.reduce((a, b) => a - b)), 1),
  quotient: new Builtin(quotient, 2, 2),
  remainder: new Builtin((a, b) => a - b * quotient(a, b), 2, 2),
  "=": new Builtin((a, b) => ints([a, b]) && a === b, 2, 2),
  "<": new Builtin((a, b) => ints([a, b]) && a < b, 2, 2),
  ">": new Builtin((a, b) => ints([a, b]) && a > b, 2, 2),
  cons: new Builtin((a, b) => new Pair(a, b), 2, 2),
  car: new Builtin((x) => pair(x).car, 1, 1),
  cdr: new Builtin((x) => pair(x).cdr, 1, 1),
  list: new Builtin((...xs) => fromList(xs), 0),
  "null?": new Builtin((x) => x === NIL, 1, 1),
  "pair?": new Builtin((x) => x instanceof Pair, 1, 1),
  not: new Builtin((x) => x === false, 1, 1),
})) GLOBAL.vars.set(sym(name), b);

function run(forms, env) {
  let v;
  for (const f of forms) v = evaluate(f, env);
  return v;
}

function evaluate(x, env) {
  if (x instanceof Sym) return env.find(x).vars.get(x);
  if (!(x instanceof Pair)) return x;
  const head = x.car, args = toList(x.cdr);
  if (head === QUOTE) return args[0];
  if (head === IF) return evaluate(evaluate(args[0], env) !== false ? args[1] : args[2], env);
  if (head === DEFINE) {
    if (args[0] instanceof Pair) {
      env.vars.set(args[0].car, new Lambda(toList(args[0].cdr), args.slice(1), env));
      return args[0].car;
    }
    env.vars.set(args[0], evaluate(args[1], env));
    return args[0];
  }
  if (head === SET) {
    const v = evaluate(args[1], env);
    env.find(args[0]).vars.set(args[0], v);
    return v;
  }
  if (head === LAMBDA) return new Lambda(toList(args[0]), args.slice(1), env);
  if (head === LET) {
    const frame = new Env(env);
    for (const b of toList(args[0])) frame.vars.set(b.car, evaluate(b.cdr.car, env));
    return run(args.slice(1), frame);
  }
  if (head === BEGIN) return run(args, env);
  const f = evaluate(head, env), vals = args.map((a) => evaluate(a, env));
  if (f instanceof Builtin) {
    if (vals.length < f.lo || vals.length > f.hi) throw new LispError("wrong number of arguments");
    return f.fn(...vals);
  }
  if (!(f instanceof Lambda)) throw new LispError("not a procedure");
  if (vals.length !== f.params.length) throw new LispError("wrong number of arguments");
  const frame = new Env(f.env);
  f.params.forEach((p, i) => frame.vars.set(p, vals[i]));
  return run(f.body, frame);
}

const toks = require("fs").readFileSync(0, "utf8").match(/[()']|[^\s()']+/g) || [];
const out = [];
for (const form of toList(read(["(", ...toks, ")"][Symbol.iterator]()))) {
  try {
    const v = evaluate(form, GLOBAL);
    if (!(form instanceof Pair && form.car === DEFINE)) out.push(show(v));
  } catch (e) {
    if (!(e instanceof LispError)) throw e;
    out.push(`error: ${e.message}`);
  }
}
process.stdout.write(out.join("\n") + "\n");
