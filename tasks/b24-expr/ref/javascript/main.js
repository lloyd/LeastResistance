"use strict";
const LO = -(1n << 63n), HI = (1n << 63n) - 1n;

class SyntaxFail extends Error {}

// Evaluates while parsing: post-order evaluation is the order in which the
// recursive descent finishes each node. The first evaluation error is kept,
// but parsing goes on because a later syntax error wins over it.
function evaluate(s) {
  let i = 0, col = 0, tok = "", err = null;
  const isDigit = (c) => c >= "0" && c <= "9";
  const advance = () => {
    while (s[i] === " ") i++;
    let j = Math.min(i + 1, s.length);
    if (isDigit(s[i])) while (isDigit(s[j])) j++;
    col = i + 1;
    tok = s.slice(i, j);
    i = j;
  };
  const at = (ops) => tok.length === 1 && ops.includes(tok);
  const unexpected = () => {
    throw new SyntaxFail(`error at ${col}: unexpected ` + (tok ? `'${tok}'` : "end of input"));
  };
  const bad = (c, msg) => {
    err ??= `error at ${c}: ${msg}`;
    return 0n;
  };
  const fit = (v, c) => (v < LO || v > HI ? bad(c, "overflow") : v);

  const expr = () => {
    let a = term();
    while (at("+-")) {
      const op = tok, c = col;
      advance();
      const b = term();
      a = fit(op === "+" ? a + b : a - b, c);
    }
    return a;
  };
  const term = () => {
    let a = unary();
    while (at("*/%")) {
      const op = tok, c = col;
      advance();
      const b = unary();
      if (op === "*") a = fit(a * b, c);
      else if (b === 0n) a = bad(c, "division by zero");
      else a = op === "/" ? fit(a / b, c) : a % b;
    }
    return a;
  };
  const unary = () => {
    if (at("-")) {
      const c = col;
      advance();
      return fit(-unary(), c);
    }
    const a = primary();
    if (!at("^")) return a;
    const c = col;
    advance();
    let b = unary();
    if (b < 0n) return bad(c, "negative exponent");
    if (b >= 64n) {
      if (a < -1n || a > 1n) return bad(c, "overflow");
      b = 62n + (b % 2n);
    }
    return fit(a ** b, c);
  };
  const primary = () => {
    if (isDigit(tok[0])) {
      const v = BigInt(tok);
      if (v > HI) throw new SyntaxFail(`error at ${col}: number too large`);
      advance();
      return v;
    }
    if (!at("(")) unexpected();
    advance();
    const v = expr();
    if (!at(")")) unexpected();
    advance();
    return v;
  };

  try {
    advance();
    const v = expr();
    if (tok) unexpected();
    return err ?? String(v);
  } catch (e) {
    if (e instanceof SyntaxFail) return e.message;
    throw e;
  }
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
process.stdout.write(lines.slice(1, +lines[0] + 1).map(evaluate).join("\n") + "\n");
