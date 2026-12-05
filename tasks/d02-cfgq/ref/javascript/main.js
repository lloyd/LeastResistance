"use strict";

const fs = require("fs");

const NAME_RE = /^[a-z][a-z0-9_]*$/;
const INT_RE = /^-?[0-9]+$/;
// Ints are signed 64-bit, beyond what a Number holds exactly.
const INT_MIN = -(2n ** 63n);
const INT_MAX = 2n ** 63n - 1n;
const ESCAPES = { '"': '"', "\\": "\\", $: "$", t: "\t" };

const isWs = (c) => c === " " || c === "\t";
const trim = (s) => s.replace(/^[ \t]+|[ \t]+$/g, "");
const isName = (s) => NAME_RE.test(s);

class ParseError extends Error {}
class QueryError extends Error {}

class IntValue {
  constructor(num) {
    this.num = num;
  }

  get kind() {
    return "int";
  }

  show() {
    return String(this.num);
  }
}

class BoolValue {
  constructor(flag) {
    this.flag = flag;
  }

  get kind() {
    return "bool";
  }

  show() {
    return String(this.flag);
  }
}

class StringValue {
  constructor(parts) {
    this.parts = parts;
  }

  get kind() {
    return "string";
  }

  show(expander, context, quote) {
    const text = this.parts.map((p) => (typeof p === "string" ? p : expander.resolve(p, context))).join("");
    return quote ? `"${text}"` : text;
  }
}

class ListValue {
  constructor(items) {
    this.items = items;
  }

  get kind() {
    return "list";
  }

  show(expander, context) {
    return "[" + this.items.map((v) => v.show(expander, context, true)).join(", ") + "]";
  }
}

/**
 * Splits string text into literal pieces and references. A reference is
 * { section, key }; a null section names a key of the section the value is
 * expanded for.
 */
function parseParts(text, escapes) {
  const parts = [];
  let buf = "";
  let i = 0;
  while (i < text.length) {
    const c = text[i];
    if (escapes && c === "\\") {
      const e = text[i + 1];
      if (!(e in ESCAPES)) throw new ParseError("bad escape");
      buf += ESCAPES[e];
      i += 2;
    } else if (text.startsWith("${", i)) {
      const end = text.indexOf("}", i);
      if (end < 0) throw new ParseError("bad reference");
      const inner = text.slice(i + 2, end);
      let ref;
      if (isName(inner)) {
        ref = { section: null, key: inner };
      } else {
        const dot = inner.indexOf(".");
        const sec = inner.slice(0, dot);
        const key = inner.slice(dot + 1);
        if (dot < 0 || !isName(sec) || !isName(key)) throw new ParseError("bad reference");
        ref = { section: sec, key };
      }
      if (buf) parts.push(buf);
      parts.push(ref);
      buf = "";
      i = end + 1;
    } else {
      buf += c;
      i += 1;
    }
  }
  if (buf) parts.push(buf);
  return parts;
}

/** Returns the index of the quote closing the string that opens at text[start]. */
function scanQuoted(text, start) {
  for (let i = start + 1; i < text.length; i++) {
    if (text[i] === "\\") i++;
    else if (text[i] === '"') return i;
  }
  throw new ParseError("unterminated string");
}

function parseScalar(text) {
  if (text === "true" || text === "false") return new BoolValue(text === "true");
  if (!INT_RE.test(text)) return null;
  const num = BigInt(text);
  if (num < INT_MIN || num > INT_MAX) throw new ParseError("integer out of range");
  return new IntValue(num);
}

function skipWs(text, i) {
  while (i < text.length && isWs(text[i])) i++;
  return i;
}

function parseList(text) {
  const items = [];
  let i = 1;
  for (;;) {
    i = skipWs(text, i);
    if (items.length === 0 && text[i] === "]") {
      i++;
      break;
    }
    if (text[i] === '"') {
      const close = scanQuoted(text, i);
      items.push(new StringValue(parseParts(text.slice(i + 1, close), true)));
      i = close + 1;
    } else {
      let end = i;
      while (end < text.length && text[end] !== "," && text[end] !== "]") end++;
      const item = parseScalar(trim(text.slice(i, end)));
      if (item === null) throw new ParseError("bad list");
      items.push(item);
      i = end;
    }
    i = skipWs(text, i);
    if (text[i] === ",") {
      i++;
    } else if (text[i] === "]") {
      i++;
      break;
    } else {
      throw new ParseError("bad list");
    }
  }
  if (trim(text.slice(i)) !== "") throw new ParseError("bad list");
  return new ListValue(items);
}

function parseValue(text) {
  if (text === "") throw new ParseError("missing value");
  const scalar = parseScalar(text);
  if (scalar !== null) return scalar;
  if (text[0] === '"') {
    const close = scanQuoted(text, 0);
    if (trim(text.slice(close + 1)) !== "") throw new ParseError("trailing text");
    return new StringValue(parseParts(text.slice(1, close), true));
  }
  if (text[0] === "[") return parseList(text);
  return new StringValue(parseParts(text, false));
}

class Config {
  constructor() {
    this.sections = new Map();
  }

  header(line) {
    if (!line.endsWith("]")) throw new ParseError("bad section header");
    const inner = line.slice(1, -1);
    const colon = inner.indexOf(":");
    const name = trim(colon < 0 ? inner : inner.slice(0, colon));
    const parents = colon < 0 ? [] : inner.slice(colon + 1).split(",").map(trim);
    if (!isName(name) || !parents.every(isName)) throw new ParseError("bad section header");
    if (colon >= 0 && this.sections.has(name)) throw new ParseError("parents redeclared");
    parents.forEach((p, i) => {
      if (parents.indexOf(p) < i) throw new ParseError(`duplicate parent ${p}`);
      if (!this.sections.has(p)) throw new ParseError(`unknown parent ${p}`);
    });
    if (!this.sections.has(name)) {
      this.sections.set(name, { name, parents: parents.map((p) => this.sections.get(p)), entries: new Map() });
    }
    return this.sections.get(name);
  }

  entry(current, line) {
    const eq = line.indexOf("=");
    if (eq < 0) throw new ParseError("missing =");
    const key = trim(line.slice(0, eq));
    if (!isName(key)) throw new ParseError("bad key");
    if (current === null) throw new ParseError("key outside section");
    const value = parseValue(trim(line.slice(eq + 1)));
    if (current.entries.has(key)) throw new ParseError(`duplicate key ${key}`);
    Config.store(current, key, value);
  }

  static store(section, key, value) {
    section.entries.set(key, value);
  }

  parse(lines) {
    let current = null;
    lines.forEach((raw, n) => {
      const line = trim(raw);
      try {
        if (line === "" || line[0] === "#" || line[0] === ";") return;
        if (line[0] === "[") current = this.header(line);
        else this.entry(current, line);
      } catch (err) {
        if (err instanceof ParseError) throw new ParseError(`line ${n + 1}: ${err.message}`);
        throw err;
      }
    });
  }

  section(name) {
    const s = this.sections.get(name);
    if (s === undefined) throw new QueryError(`no section ${name}`);
    return s;
  }

  /** The section, then each parent's lineage in turn, each section once. */
  static lineage(section) {
    const order = [];
    const visit = (s) => {
      if (order.includes(s)) return;
      order.push(s);
      s.parents.forEach(visit);
    };
    visit(section);
    return order;
  }

  /** The section of the lineage that holds key, or undefined. */
  static owner(section, key) {
    return Config.lineage(section).find((s) => s.entries.has(key));
  }

  /** The value of key as seen from section, or undefined. */
  lookup(section, key) {
    return Config.owner(section, key)?.entries.get(key);
  }

  keys(section) {
    const all = new Set();
    for (const s of Config.lineage(section)) for (const k of s.entries.keys()) all.add(k);
    return [...all].sort();
  }

  value(sec, key) {
    const v = this.lookup(this.section(sec), key);
    if (v === undefined) throw new QueryError(`no key ${sec}.${key}`);
    return v;
  }
}

/**
 * Expands references; active holds the "section.key" pairs being expanded,
 * so a reference back into one of them is a cycle. A bare reference resolves
 * in the section the value is expanded for, which for an inherited value is
 * not the one holding it.
 */
class Expander {
  constructor(config, sec, key) {
    this.config = config;
    this.active = [`${sec}.${key}`];
  }

  resolve(ref, context) {
    const sec = ref.section ?? context;
    const section = this.config.sections.get(sec);
    const value = section && this.config.lookup(section, ref.key);
    const pair = `${sec}.${ref.key}`;
    if (value === undefined) throw new QueryError(`undefined reference ${pair}`);
    if (this.active.includes(pair)) throw new QueryError(`reference cycle at ${pair}`);
    this.active.push(pair);
    try {
      return value.show(this, sec, false);
    } finally {
      this.active.pop();
    }
  }
}

function expand(config, sec, key, value) {
  return value.show(new Expander(config, sec, key), sec, false);
}

function splitPath(path) {
  const dot = path.indexOf(".");
  const sec = path.slice(0, dot);
  const key = path.slice(dot + 1);
  if (dot < 0 || !isName(sec) || !isName(key)) throw new QueryError("bad query");
  return [sec, key];
}

const orNone = (words) => (words.length ? words.join(" ") : "(none)");

function sum(value) {
  if (value.kind === "int") return String(value.num);
  if (value.kind !== "list" || value.items.some((v) => v.kind !== "int")) throw new QueryError("not numeric");
  let total = 0n;
  for (const item of value.items) {
    total += item.num;
    if (total < INT_MIN || total > INT_MAX) throw new QueryError("overflow");
  }
  return String(total);
}

const ARITY = new Map([
  ["sections", 0],
  ["keys", 1],
  ["get", 1],
  ["type", 1],
  ["has", 1],
  ["len", 1],
  ["sum", 1],
  ["dump", 1],
  ["unset", 1],
  ["origin", 1],
  ["lineage", 1],
]);

function setQuery(config, line) {
  const rest = trim(line).slice(3).replace(/^[ \t]+/, "");
  const m = /^(\S+)[ \t]+(.*)$/.exec(rest);
  if (m === null) throw new QueryError("bad query");
  const [sec, key] = splitPath(m[1]);
  const section = config.section(sec);
  let value;
  try {
    value = parseValue(trim(m[2]));
  } catch (err) {
    if (err instanceof ParseError) throw new QueryError(err.message);
    throw err;
  }
  Config.store(section, key, value);
  return ["ok"];
}

function query(config, line) {
  const words = line.split(/[ \t]+/).filter((w) => w !== "");
  const cmd = words[0];
  if (cmd === "set") return setQuery(config, line);
  if (!ARITY.has(cmd) || words.length !== ARITY.get(cmd) + 1) throw new QueryError("bad query");
  if (cmd === "sections") return [orNone([...config.sections.keys()])];
  if (cmd === "keys") return [orNone(config.keys(config.section(words[1])))];
  if (cmd === "lineage") return [Config.lineage(config.section(words[1])).map((s) => s.name).join(" ")];
  if (cmd === "dump") {
    const s = config.section(words[1]);
    const out = [`[${s.name}]`];
    for (const k of config.keys(s)) {
      try {
        out.push(`${k} = ${expand(config, s.name, k, config.lookup(s, k))}`);
      } catch (err) {
        if (!(err instanceof QueryError)) throw err;
        out.push(`${k} ! ${err.message}`);
      }
    }
    return out;
  }
  const [sec, key] = splitPath(words[1]);
  if (cmd === "has") return [String(config.lookup(config.section(sec), key) !== undefined)];
  if (cmd === "unset") {
    if (!config.section(sec).entries.delete(key)) throw new QueryError(`no key ${sec}.${key}`);
    return ["ok"];
  }
  const value = config.value(sec, key);
  switch (cmd) {
    case "type":
      return [value.kind];
    case "origin":
      return [Config.owner(config.section(sec), key).name];
    case "get":
      return [expand(config, sec, key, value)];
    case "sum":
      return [sum(value)];
    default:
      if (value.kind === "list") return [String(value.items.length)];
      if (value.kind === "string") return [String(expand(config, sec, key, value).length)];
      throw new QueryError("no length");
  }
}

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  if (lines.length > 0 && lines[lines.length - 1] === "") lines.pop();
  let split = lines.findIndex((l) => trim(l) === "%%");
  if (split < 0) split = lines.length;
  const config = new Config();
  try {
    config.parse(lines.slice(0, split));
  } catch (err) {
    if (!(err instanceof ParseError)) throw err;
    process.stdout.write(`error: ${err.message}\n`);
    return;
  }
  const out = [];
  for (const line of lines.slice(split + 1)) {
    if (line.trim() === "") continue;
    try {
      out.push(...query(config, trim(line)));
    } catch (err) {
      if (!(err instanceof QueryError)) throw err;
      out.push(`error: ${err.message}`);
    }
  }
  process.stdout.write(out.map((l) => l + "\n").join(""));
}

main();
