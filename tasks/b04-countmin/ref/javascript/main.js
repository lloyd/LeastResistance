const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [d, w, seed, mode, q] = lines[0].split(" ");
const M64 = (1n << 64n) - 1n, GOLDEN = 0x9e3779b97f4a7c15n, bw = BigInt(w);
const mix64 = (x) => {
  let z = (x + GOLDEN) & M64;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  return z ^ (z >> 31n);
};
const seeds = [], rows = [];
for (let j = 0n; j < BigInt(d); j++) {
  seeds.push(mix64((BigInt(seed) + j * GOLDEN) & M64));
  rows.push(new BigInt64Array(+w));
}
const out = [];
for (const line of lines.slice(1, +q + 1)) {
  const [op, a, b] = line.split(" ");
  if (op === "dump") {
    for (const r of rows) out.push(r.join(" "));
    continue;
  }
  const x = BigInt(a);
  const cols = seeds.map((s) => Number(mix64(x ^ s) % bw));
  let est = rows[0][cols[0]];
  rows.forEach((r, j) => {
    if (r[cols[j]] < est) est = r[cols[j]];
  });
  if (op === "est") out.push(est);
  else if (mode === "plain") rows.forEach((r, j) => (r[cols[j]] += BigInt(b)));
  else {
    const v = est + BigInt(b);
    rows.forEach((r, j) => {
      if (r[cols[j]] < v) r[cols[j]] = v;
    });
  }
}
process.stdout.write(out.map((s) => s + "\n").join(""));
