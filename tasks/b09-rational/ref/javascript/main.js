// Values reach 2^63, beyond the 2^53 that a Number holds exactly.
const gcd = (a, b) => {
  if (a < 0n) a = -a;
  while (b) [a, b] = [b, a % b];
  return a;
};
const floordiv = (a, b) => {
  const q = a / b;
  return a % b !== 0n && (a < 0n) !== (b < 0n) ? q - 1n : q;
};
const parse = (s) => {
  const [n, d] = s.split("/").map(BigInt);
  const g = gcd(n, d < 0n ? -d : d);
  return d < 0n ? [-n / g, -d / g] : [n / g, d / g];
};
const add = ([a, b], [c, d]) => {
  const g = gcd(b, d);
  const t = a * (d / g) + c * (b / g);
  const h = gcd(t, g);
  return [t / h, (b / g) * (d / h)];
};
const mul = ([a, b], [c, d]) => {
  const g1 = gcd(a, d), g2 = gcd(c, b);
  return [(a / g1) * (c / g2), (b / g2) * (d / g1)];
};

function run([op, s1, s2]) {
  let [a, b] = parse(s1);
  if (op === "floor") return String(floordiv(a, b));
  if (op === "cf") {
    const qs = [];
    while (b) {
      const q = floordiv(a, b);
      qs.push(q);
      [a, b] = [b, a - q * b];
    }
    return qs.length > 1 ? `[${qs[0]}; ${qs.slice(1).join(", ")}]` : `[${qs[0]}]`;
  }
  const [c, d] = parse(s2);
  let r;
  if (op === "div") {
    if (c === 0n) return "division by zero";
    r = mul([a, b], c < 0n ? [-d, -c] : [d, c]);
  } else if (op === "mul") r = mul([a, b], [c, d]);
  else r = add([a, b], [op === "add" ? c : -c, d]);
  if (op === "cmp") return r[0] < 0n ? "<" : r[0] > 0n ? ">" : "=";
  return `${r[0]}/${r[1]}`;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = lines.slice(1, +lines[0] + 1).map((l) => run(l.split(" ")));
process.stdout.write(out.join("\n") + "\n");
