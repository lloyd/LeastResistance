const POPS = { pop: 1, dup: 1, neg: 1, not: 1, jz: 1, jnz: 1, store: 1, print: 1,
  swap: 2, over: 2, add: 2, sub: 2, mul: 2, div: 2, mod: 2, eq: 2, lt: 2, gt: 2 };
const BIN = {
  add: (b, a) => b + a, sub: (b, a) => b - a, mul: (b, a) => b * a, div: (b, a) => b / a, mod: (b, a) => b % a,
  eq: (b, a) => BigInt(b === a), lt: (b, a) => BigInt(b < a), gt: (b, a) => BigInt(b > a),
};
const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [n, limit] = lines[0].split(" ").map(Number);
const prog = lines.slice(1, n + 1).map((l) => l.split(" "));
const st = [], frames = [{ ret: 0, locals: new Array(8).fill(0n) }], out = [];
let pc = 0, steps = 0;
while (pc < n) {
  const [op, s] = prog[pc];
  let err = null;
  if (steps === limit) err = "step limit exceeded";
  else if (st.length < (POPS[op] || 0)) err = "stack underflow";
  else if ((op === "div" || op === "mod") && st[st.length - 1] === 0n) err = "division by zero";
  else if (["push", "dup", "over", "load"].includes(op) && st.length === 1000) err = "stack overflow";
  else if (op === "call" && frames.length === 256) err = "call stack overflow";
  else if (op === "ret" && frames.length === 1) err = "call stack underflow";
  if (err) {
    out.push(`error: ${err} at ${pc}`);
    break;
  }
  steps++;
  pc++;
  const locals = frames[frames.length - 1].locals;
  if (op === "halt") break;
  else if (op === "push") st.push(BigInt(s));
  else if (op === "pop") st.pop();
  else if (op === "dup") st.push(st[st.length - 1]);
  else if (op === "over") st.push(st[st.length - 2]);
  else if (op === "swap") st.push(st.pop(), st.pop());
  else if (op === "neg") st.push(BigInt.asIntN(64, -st.pop()));
  else if (op === "not") st.push(BigInt(st.pop() === 0n));
  else if (op === "jmp") pc = +s;
  else if (op === "jz") pc = st.pop() === 0n ? +s : pc;
  else if (op === "jnz") pc = st.pop() !== 0n ? +s : pc;
  else if (op === "call") {
    frames.push({ ret: pc, locals: new Array(8).fill(0n) });
    pc = +s;
  } else if (op === "ret") pc = frames.pop().ret;
  else if (op === "load") st.push(locals[+s]);
  else if (op === "store") locals[+s] = st.pop();
  else if (op === "print") out.push(String(st.pop()));
  else {
    const a = st.pop(), b = st.pop();
    st.push(BigInt.asIntN(64, BIN[op](b, a)));
  }
}
out.push(["stack:", ...st].join(" "));
process.stdout.write(out.join("\n") + "\n");
