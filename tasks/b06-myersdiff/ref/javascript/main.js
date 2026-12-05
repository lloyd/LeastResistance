const lines = require("fs").readFileSync(0, "utf8").split("\n");
const n = +lines[0];
const a = lines.slice(1, 1 + n);
const m = +lines[1 + n];
const b = lines.slice(2 + n, 2 + n + m);
// V is stored shifted by off, so diagonal k lives at index k + off.
const off = Math.min(n + m, 1000) + 1;
const v = new Array(2 * off + 1).fill(0);
const trace = [];
search: for (let d = 0; ; d++) {
  trace.push(v.slice());
  for (let k = -d; k <= d; k += 2) {
    let x = k === -d || (k !== d && v[off + k - 1] < v[off + k + 1]) ? v[off + k + 1] : v[off + k - 1] + 1;
    let y = x - k;
    while (x < n && y < m && a[x] === b[y]) x++, y++;
    v[off + k] = x;
    if (x >= n && y >= m) break search;
  }
}
const script = [];
let x = n, y = m;
for (let d = trace.length - 1; d > 0; d--) {
  const t = trace[d], k = x - y;
  const down = k === -d || (k !== d && t[off + k - 1] < t[off + k + 1]);
  const pk = down ? k + 1 : k - 1;
  const px = t[off + pk], py = px - pk;
  while (x > (down ? px : px + 1)) script.push("= " + a[--x]);
  script.push(down ? "+ " + b[py] : "- " + a[px]);
  [x, y] = [px, py];
}
while (x > 0) script.push("= " + a[--x]);
script.push(trace.length - 1);
process.stdout.write(script.reverse().join("\n") + "\n");
