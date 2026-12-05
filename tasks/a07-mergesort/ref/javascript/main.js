const d = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const n = d[0];
let a = Int32Array.from(d.slice(1, n + 1));
let b = new Int32Array(n);
let inv = 0;
for (let w = 1; w < n; w *= 2) {
  for (let lo = 0; lo < n; lo += 2 * w) {
    const mid = Math.min(lo + w, n), hi = Math.min(lo + 2 * w, n);
    let i = lo, j = mid, k = lo;
    while (i < mid && j < hi) {
      if (a[j] < a[i]) {
        inv += mid - i;
        b[k++] = a[j++];
      } else b[k++] = a[i++];
    }
    while (i < mid) b[k++] = a[i++];
    while (j < hi) b[k++] = a[j++];
  }
  [a, b] = [b, a];
}
process.stdout.write(`${inv}\n${a.join(" ")}\n`);
