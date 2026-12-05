const t = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const [n, m, s, sink] = t;
const head = new Int32Array(n + 1).fill(-1), to = new Int32Array(2 * m), nxt = new Int32Array(2 * m);
// An edge and its reverse always hold its capacity between them, at most 10^9.
const cap = new Int32Array(2 * m);
const add = (e, a, b, c) => {
  to[e] = b;
  cap[e] = c;
  nxt[e] = head[a];
  head[a] = e;
};
for (let i = 0; i < m; i++) {
  const u = t[4 + 3 * i], v = t[5 + 3 * i];
  add(2 * i, u, v, t[6 + 3 * i]);
  add(2 * i + 1, v, u, 0);
}
const level = new Int32Array(n + 1);
const levels = () => {
  level.fill(-1);
  level[s] = 0;
  const q = [s];
  for (let qh = 0; qh < q.length; qh++) {
    const u = q[qh];
    for (let e = head[u]; e !== -1; e = nxt[e]) {
      if (cap[e] > 0 && level[to[e]] < 0) {
        level[to[e]] = level[u] + 1;
        q.push(to[e]);
      }
    }
  }
  return level[sink] >= 0;
};
let flow = 0;
while (levels()) {
  const it = head.slice();
  for (;;) {
    const path = [];
    let u = s;
    while (u !== sink) {
      let e = it[u];
      while (e !== -1 && !(cap[e] > 0 && level[to[e]] === level[u] + 1)) e = nxt[e];
      it[u] = e;
      if (e !== -1) {
        path.push(e);
        u = to[e];
      } else if (path.length) {
        // A dead end can never reach the sink in this phase.
        level[u] = -1;
        u = to[path.pop() ^ 1];
      } else break;
    }
    if (u !== sink) break;
    let f = Infinity;
    for (const e of path) f = Math.min(f, cap[e]);
    for (const e of path) {
      cap[e] -= f;
      cap[e ^ 1] += f;
    }
    flow += f;
  }
}
const side = ["side"], cut = ["cut"];
for (let v = 1; v <= n; v++) if (level[v] >= 0) side.push(v);
for (let i = 0; i < m; i++) if (level[t[4 + 3 * i]] >= 0 && level[t[5 + 3 * i]] < 0) cut.push(i + 1);
process.stdout.write(`flow ${flow}\n${side.join(" ")}\n${cut.join(" ")}\n`);
