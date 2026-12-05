"use strict";
// latin1 maps each byte to one character: indices are byte offsets, and
// decoded strings are kept as UTF-8 bytes, whose order is code point order.
const s = require("fs").readFileSync(0, "latin1");
const n = s.length;
const SIMPLE = { '"': '"', "\\": "\\", "/": "/", b: "\b", f: "\f", n: "\n", r: "\r", t: "\t" };
const SHORT = { '"': '\\"', "\\": "\\\\", "\b": "\\b", "\f": "\\f", "\n": "\\n", "\r": "\\r", "\t": "\\t" };

class Fail extends Error {
  constructor(at, msg) {
    super(`error at offset ${at}: ${msg}`);
  }
}

const unexpected = (i) => new Fail(i, i >= n ? "unexpected end of input" : "unexpected character");
const isDigit = (c) => c >= "0" && c <= "9";
const skipWs = (i) => {
  while (i < n && " \t\n\r".includes(s[i])) i++;
  return i;
};

function utf8(cp) {
  if (cp < 0x80) return String.fromCharCode(cp);
  if (cp < 0x800) return String.fromCharCode(0xc0 | (cp >> 6), 0x80 | (cp & 63));
  if (cp < 0x10000) return String.fromCharCode(0xe0 | (cp >> 12), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
  return String.fromCharCode(0xf0 | (cp >> 18), 0x80 | ((cp >> 12) & 63), 0x80 | ((cp >> 6) & 63), 0x80 | (cp & 63));
}

const hex = (u) => "\\u" + u.toString(16).padStart(4, "0");

function quote(str) {
  let out = '"';
  for (let i = 0; i < str.length; ) {
    let cp = str.charCodeAt(i++);
    if (cp >= 0x80) {
      const extra = cp >= 0xf0 ? 3 : cp >= 0xe0 ? 2 : 1;
      cp &= 0x3f >> extra;
      for (let k = 0; k < extra; k++) cp = (cp << 6) | (str.charCodeAt(i++) & 63);
    }
    const ch = String.fromCharCode(cp);
    if (SHORT[ch]) out += SHORT[ch];
    else if (cp >= 0x20 && cp < 0x7f) out += ch;
    else if (cp < 0x10000) out += hex(cp);
    else out += hex(0xd800 + ((cp - 0x10000) >> 10)) + hex(0xdc00 + ((cp - 0x10000) & 0x3ff));
  }
  return out + '"';
}

// The code unit of a well-formed \u escape at i, or -1.
const hex4 = (i) => (s.startsWith("\\u", i) && /^[0-9a-fA-F]{4}$/.test(s.slice(i + 2, i + 6)) ? parseInt(s.slice(i + 2, i + 6), 16) : -1);

function string(i) {
  let out = "";
  for (i++; ; ) {
    let j = i;
    while (j < n && s[j] !== '"' && s[j] !== "\\" && s.charCodeAt(j) >= 0x20) j++;
    out += s.slice(i, j);
    i = j;
    if (i >= n) throw unexpected(i);
    if (s[i] === '"') return [out, i + 1];
    if (s.charCodeAt(i) < 0x20) throw new Fail(i, "control character in string");
    if (Object.hasOwn(SIMPLE, s[i + 1] ?? "")) {
      out += SIMPLE[s[i + 1]];
      i += 2;
      continue;
    }
    let u = s[i + 1] === "u" ? hex4(i) : -1;
    if (u < 0) throw new Fail(i, "invalid escape");
    if (u >= 0xd800 && u <= 0xdfff) {
      const lo = hex4(i + 6);
      if (u >= 0xdc00 || lo < 0xdc00 || lo > 0xdfff) throw new Fail(i, "invalid surrogate");
      u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
      i += 6;
    }
    out += utf8(u);
    i += 6;
  }
}

function digits(i) {
  let j = i;
  while (isDigit(s[j])) j++;
  if (j === i) throw unexpected(i);
  return j;
}

function number(start) {
  const neg = s[start] === "-";
  let i = start + neg;
  const intStart = i;
  i = s[i] === "0" ? i + 1 : digits(i);
  let mantissa = s.slice(intStart, i), exp = 0;
  if (s[i] === ".") {
    const j = digits(i + 1);
    mantissa += s.slice(i + 1, j);
    exp -= j - i - 1;
    i = j;
  }
  if (s[i] === "e" || s[i] === "E") {
    const j = i + 1 + (s[i + 1] === "+" || s[i + 1] === "-");
    const k = digits(j);
    exp += Number(s.slice(i + 1, k));
    i = k;
  }
  // The value is mantissa * 10^exp: compared as decimal strings, never as
  // doubles, which cannot hold 64-bit integers exactly.
  const sig = mantissa.replace(/^0+/, "");
  if (!sig) return ["0", i];
  const trimmed = sig.replace(/0+$/, "");
  exp += sig.length - trimmed.length;
  if (exp < 0) throw new Fail(start, "number is not an integer");
  const limit = neg ? "9223372036854775808" : "9223372036854775807";
  if (trimmed.length + exp > 19) throw new Fail(start, "number out of range");
  const text = trimmed + "0".repeat(exp);
  if (text.length === 19 && text > limit) throw new Fail(start, "number out of range");
  return [(neg ? "-" : "") + text, i];
}

function value(i) {
  i = skipWs(i);
  const c = s[i];
  if (c === "{") {
    const members = new Map();
    i = skipWs(i + 1);
    if (s[i] === "}") return ["{}", i + 1];
    for (;;) {
      i = skipWs(i);
      if (s[i] !== '"') throw unexpected(i);
      const [key, j] = string(i);
      if (members.has(key)) throw new Fail(i, "duplicate key");
      i = skipWs(j);
      if (s[i] !== ":") throw unexpected(i);
      const [v, k] = value(i + 1);
      members.set(key, v);
      i = skipWs(k);
      if (s[i] === "}") {
        const keys = [...members.keys()].sort((a, b) => (a < b ? -1 : 1));
        return ["{" + keys.map((key) => quote(key) + ":" + members.get(key)).join(",") + "}", i + 1];
      }
      if (s[i] !== ",") throw unexpected(i);
      i++;
    }
  }
  if (c === "[") {
    const items = [];
    i = skipWs(i + 1);
    if (s[i] === "]") return ["[]", i + 1];
    for (;;) {
      const [v, j] = value(i);
      items.push(v);
      i = skipWs(j);
      if (s[i] === "]") return ["[" + items.join(",") + "]", i + 1];
      if (s[i] !== ",") throw unexpected(i);
      i++;
    }
  }
  if (c === '"') {
    const [str, j] = string(i);
    return [quote(str), j];
  }
  for (const word of ["true", "false", "null"]) {
    if (c !== word[0]) continue;
    for (let k = 0; k < word.length; k++) if (s[i + k] !== word[k]) throw unexpected(i + k);
    return [word, i + word.length];
  }
  if (c === "-" || isDigit(c)) return number(i);
  throw unexpected(i);
}

try {
  const [out, end] = value(0);
  const rest = skipWs(end);
  if (rest < n) throw unexpected(rest);
  process.stdout.write(out + "\n");
} catch (e) {
  if (!(e instanceof Fail)) throw e;
  process.stdout.write(e.message + "\n");
}
