const d = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean);
const fib = (n, p) => {
  if (n === 0n) return [0n, 1n];
  const [a, b] = fib(n >> 1n, p);
  const c = (a * ((2n * b - a + p) % p)) % p;
  const e = (a * a + b * b) % p;
  return n & 1n ? [e, (c + e) % p] : [c, e];
};
const out = [];
for (let i = 1; i < d.length; i += 2) out.push(fib(BigInt(d[i]), BigInt(d[i + 1]))[0]);
process.stdout.write(out.join("\n") + "\n");
