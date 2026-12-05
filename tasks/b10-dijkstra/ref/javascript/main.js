const t = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const MOD = 1000000007;
const [n, m, s] = t;
const adj = Array.from({ length: n + 1 }, () => []);
for (let i = 3; i < 3 + 3 * m; i += 3) adj[t[i]].push(t[i + 1], t[i + 2]);
const dist = new Array(n + 1).fill(Infinity), ways = new Array(n + 1).fill(0);
dist[s] = 0;
ways[s] = 1;
// Distances stay below 2^53, so plain numbers are exact.
const hd = [], hv = [];
const push = (d, v) => {
  let i = hd.length;
  hd.push(d);
  hv.push(v);
  while (i > 0 && hd[(i - 1) >> 1] > d) {
    const p = (i - 1) >> 1;
    hd[i] = hd[p];
    hv[i] = hv[p];
    i = p;
  }
  hd[i] = d;
  hv[i] = v;
};
const pop = () => {
  const d = hd.pop(), v = hv.pop(), len = hd.length;
  if (!len) return;
  let i = 0;
  for (;;) {
    let c = 2 * i + 1;
    if (c >= len) break;
    if (c + 1 < len && hd[c + 1] < hd[c]) c++;
    if (hd[c] >= d) break;
    hd[i] = hd[c];
    hv[i] = hv[c];
    i = c;
  }
  hd[i] = d;
  hv[i] = v;
};
push(0, s);
while (hd.length) {
  const d = hd[0], u = hv[0];
  pop();
  if (d > dist[u]) continue;
  const a = adj[u];
  for (let j = 0; j < a.length; j += 2) {
    const v = a[j], nd = d + a[j + 1];
    if (nd < dist[v]) {
      dist[v] = nd;
      ways[v] = ways[u];
      push(nd, v);
    } else if (nd === dist[v]) {
      ways[v] = (ways[v] + ways[u]) % MOD;
    }
  }
}
const pred = new Int32Array(n + 1);
for (let u = n; u >= 1; u--) {
  const a = adj[u];
  for (let j = 0; j < a.length; j += 2) if (dist[u] + a[j + 1] === dist[a[j]]) pred[a[j]] = u;
}
const out = [];
for (let i = 4 + 3 * m; i < 4 + 3 * m + t[3 + 3 * m]; i++) {
  const x = t[i];
  if (dist[x] === Infinity) {
    out.push("unreachable");
    continue;
  }
  const path = [x];
  while (path[path.length - 1] !== s) path.push(pred[path[path.length - 1]]);
  out.push(`${dist[x]} ${ways[x]} ${path.reverse().join(" ")}`);
}
process.stdout.write(out.join("\n") + "\n");
