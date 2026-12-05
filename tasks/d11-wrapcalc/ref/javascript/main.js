const W = (x) => BigInt.asIntN(64, x);
const U = (x) => BigInt.asUintN(64, x);
const MAX = (1n << 63n) - 1n, MINV = -(1n << 63n);
const bool = (c) => (c ? 1n : 0n);
const outside = (x) => bool(x > MAX || x < MINV);
// BigInt division truncates toward zero, like the spec's div and mod.
const fdiv = (a, b) => {
  const q = a / b;
  return a % b !== 0n && a < 0n !== b < 0n ? q - 1n : q;
};
// Operands arrive signed; every result is reduced to a signed 64-bit value.
const OPS = {
  add: (a, b) => a + b,
  sub: (a, b) => a - b,
  mul: (a, b) => a * b,
  div: (a, b) => a / b,
  mod: (a, b) => a % b,
  fdiv,
  fmod: (a, b) => a - b * fdiv(a, b),
  udiv: (a, b) => U(a) / U(b),
  umod: (a, b) => U(a) % U(b),
  and: (a, b) => a & b,
  or: (a, b) => a | b,
  xor: (a, b) => a ^ b,
  shl: (a, b) => a << (b & 63n),
  shr: (a, b) => U(a) >> (b & 63n),
  sar: (a, b) => a >> (b & 63n),
  rotl: (a, b) => (U(a) << (b & 63n)) | (U(a) >> (64n - (b & 63n))),
  lt: (a, b) => bool(a < b),
  ult: (a, b) => bool(U(a) < U(b)),
  mulhu: (a, b) => (U(a) * U(b)) >> 64n,
  mulhs: (a, b) => (a * b) >> 64n,
  addv: (a, b) => outside(a + b),
  subv: (a, b) => outside(a - b),
  mulv: (a, b) => outside(a * b),
};
const DIVS = new Set(["div", "mod", "fdiv", "fmod", "udiv", "umod"]);

const run = (line) => {
  const st = [];
  for (const tok of line.split(" ")) {
    const f = OPS[tok];
    if (f) {
      const b = st.pop(), a = st.pop();
      if (b === 0n && DIVS.has(tok)) return "error";
      st.push(W(f(a, b)));
    } else if (tok === "neg") st.push(W(-st.pop()));
    else if (tok === "not") st.push(~st.pop());
    else if (tok === "dup") st.push(st[st.length - 1]);
    else if (tok === "drop") st.pop();
    else if (tok === "swap") st.push(st.pop(), st.pop());
    else if (tok === "over") st.push(st[st.length - 2]);
    else st.push(W(BigInt(tok)));
  }
  const v = st[st.length - 1];
  return `${v} ${U(v)} ${U(v).toString(16).padStart(16, "0")}`;
};

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = lines.slice(1, 1 + Number(lines[0])).map(run);
process.stdout.write(out.join("\n") + "\n");
