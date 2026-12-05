const data = require("fs").readFileSync(0, "utf8").split("\n");
const [n, q] = data[0].split(" ").map(Number);
let log = 1;
while (1 << log < n) log++;
const size = 1 << log;
// Sums reach 5.5e16, past 2^53, so they are BigInt; values and tags stay below 2^53 and are Numbers.
const sm = new Array(2 * size).fill(0n);
const mn = new Array(2 * size).fill(Infinity);
const tset = new Array(2 * size).fill(false);
const tval = new Array(2 * size).fill(0);
const len = new Array(2 * size);
for (let k = 1; k < 2 * size; k++) len[k] = BigInt(size >> (31 - Math.clz32(k)));
data[1].split(" ").forEach((x, i) => {
  sm[size + i] = BigInt(x);
  mn[size + i] = Number(x);
});
const pull = (k) => {
  sm[k] = sm[2 * k] + sm[2 * k + 1];
  mn[k] = Math.min(mn[2 * k], mn[2 * k + 1]);
};
for (let k = size - 1; k > 0; k--) pull(k);

function apply(k, set, v) {
  if (set) {
    sm[k] = BigInt(v) * len[k];
    mn[k] = tval[k] = v;
    tset[k] = true;
  } else {
    sm[k] += BigInt(v) * len[k];
    mn[k] += v;
    tval[k] += v;
  }
}

function push(k) {
  if (tset[k] || tval[k]) {
    apply(2 * k, tset[k], tval[k]);
    apply(2 * k + 1, tset[k], tval[k]);
    tset[k] = false;
    tval[k] = 0;
  }
}

const out = [];
for (const line of data.slice(2, 2 + q)) {
  const [op, a, b, v] = line.split(" ");
  let l = +a + size, r = +b + 1 + size;
  for (let i = log; i > 0; i--) {
    push(l >> i);
    push((r - 1) >> i);
  }
  if (op === "add" || op === "set") {
    const [l0, r0, set, x] = [l, r, op === "set", +v];
    for (; l < r; l >>= 1, r >>= 1) {
      if (l & 1) apply(l++, set, x);
      if (r & 1) apply(--r, set, x);
    }
    for (let i = 1; i <= log; i++) {
      if ((l0 >> i) << i < l0) pull(l0 >> i);
      if ((((r0 - 1) >> i) + 1) << i > r0) pull((r0 - 1) >> i);
    }
  } else {
    let s = 0n, m = Infinity;
    for (; l < r; l >>= 1, r >>= 1) {
      if (l & 1) {
        s += sm[l];
        m = Math.min(m, mn[l++]);
      }
      if (r & 1) {
        s += sm[--r];
        m = Math.min(m, mn[r]);
      }
    }
    out.push(op === "sum" ? s : m);
  }
}
process.stdout.write(out.join("\n") + "\n");
