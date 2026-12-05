const t = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const [n, m] = t;
const adj = Array.from({ length: n + 1 }, () => []);
for (let i = 2; i < 2 + 2 * m; i += 2) adj[t[i]].push(t[i + 1]);
// Iterative Tarjan: a long path would overflow the call stack.
const idx = new Int32Array(n + 1), low = new Int32Array(n + 1), comp = new Int32Array(n + 1);
const it = new Int32Array(n + 1), onstk = new Uint8Array(n + 1);
const stk = [], cs = [];
let counter = 0, k = 0;
const visit = (v) => {
  idx[v] = low[v] = ++counter;
  stk.push(v);
  onstk[v] = 1;
  cs.push(v);
};
for (let root = 1; root <= n; root++) {
  if (idx[root]) continue;
  visit(root);
  while (cs.length) {
    const v = cs[cs.length - 1];
    if (it[v] < adj[v].length) {
      const w = adj[v][it[v]++];
      if (!idx[w]) visit(w);
      else if (onstk[w]) low[v] = Math.min(low[v], idx[w]);
      continue;
    }
    cs.pop();
    if (cs.length) {
      const p = cs[cs.length - 1];
      low[p] = Math.min(low[p], low[v]);
    }
    if (low[v] === idx[v]) {
      k++;
      let w;
      do {
        w = stk.pop();
        onstk[w] = 0;
        comp[w] = k;
      } while (w !== v);
    }
  }
}
const members = Array.from({ length: k + 1 }, () => []), cadj = Array.from({ length: k + 1 }, () => []);
for (let v = 1; v <= n; v++) members[comp[v]].push(v);
const stamp = new Int32Array(k + 1), deg = new Int32Array(k + 1);
let e = 0;
for (let a = 1; a <= k; a++) {
  for (const u of members[a]) {
    for (const v of adj[u]) {
      const b = comp[v];
      if (b !== a && stamp[b] !== a) {
        stamp[b] = a;
        cadj[a].push(b);
        deg[b]++;
        e++;
      }
    }
  }
}
const heap = [];
const push = (v) => {
  let i = heap.length;
  heap.push(v);
  while (i > 0 && heap[(i - 1) >> 1] > v) {
    heap[i] = heap[(i - 1) >> 1];
    i = (i - 1) >> 1;
  }
  heap[i] = v;
};
const pop = () => {
  const top = heap[0], v = heap.pop();
  if (heap.length) {
    let i = 0;
    for (;;) {
      let c = 2 * i + 1;
      if (c >= heap.length) break;
      if (c + 1 < heap.length && heap[c + 1] < heap[c]) c++;
      if (heap[c] >= v) break;
      heap[i] = heap[c];
      i = c;
    }
    heap[i] = v;
  }
  return top;
};
for (let a = 1; a <= k; a++) if (!deg[a]) push(members[a][0]);
const out = [`${k} ${e}`];
while (heap.length) {
  const a = comp[pop()];
  out.push(members[a].join(" "));
  for (const b of cadj[a]) if (--deg[b] === 0) push(members[b][0]);
}
process.stdout.write(out.join("\n") + "\n");
