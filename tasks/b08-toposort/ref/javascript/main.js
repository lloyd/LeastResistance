const t = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const [n, m] = t;
const succ = Array.from({ length: n + 1 }, () => []);
const pred = Array.from({ length: n + 1 }, () => []);
const deg = new Int32Array(n + 1);
for (let i = 0; i < m; i++) {
  const u = t[2 + 2 * i], v = t[3 + 2 * i];
  succ[u].push(v);
  pred[v].push(u);
  deg[v]++;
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
for (let v = 1; v <= n; v++) if (deg[v] === 0) push(v);
const order = [];
while (heap.length) {
  const u = pop();
  order.push(u);
  for (const v of succ[u]) if (--deg[v] === 0) push(v);
}
if (order.length === n) {
  process.stdout.write(`order ${order.join(" ")}\n`);
} else {
  // A vertex was removed exactly when its in-degree reached zero.
  let x = 1;
  while (deg[x] === 0) x++;
  const pos = new Int32Array(n + 1).fill(-1), walk = [];
  while (pos[x] < 0) {
    pos[x] = walk.length;
    walk.push(x);
    x = Math.min(...pred[x].filter((p) => deg[p] > 0));
  }
  const cyc = walk.slice(pos[x]).reverse();
  const k = cyc.indexOf(Math.min(...cyc));
  process.stdout.write(`cycle ${cyc.slice(k).concat(cyc.slice(0, k)).join(" ")}\n`);
}
