const tok = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean);
const rows = Number(tok[0]), cols = Number(tok[1]);
const grid = tok.slice(2, 2 + rows).join("");
const start = grid.indexOf("S"), goal = grid.indexOf("G");
const cells = grid.length;
const h = (x) => Math.abs(Math.floor(x / cols) - Math.floor(goal / cols)) + Math.abs((x % cols) - (goal % cols));
const cost = new Int8Array(cells);
for (let x = 0; x < cells; x++) {
  const ch = grid.charCodeAt(x);
  cost[x] = ch === 35 ? 0 : ch >= 49 && ch <= 57 ? ch - 48 : 1;
}
const g = new Float64Array(cells).fill(Infinity), parent = new Int32Array(cells), closed = new Uint8Array(cells);
// A key packs (g + h, h, cell) into one number that orders like the tuple; it stays below 2^53.
const P = 262144, H = 1024;
const heap = [];
const push = (k) => {
  let i = heap.length;
  heap.push(k);
  while (i > 0 && heap[(i - 1) >> 1] > k) {
    heap[i] = heap[(i - 1) >> 1];
    i = (i - 1) >> 1;
  }
  heap[i] = k;
};
const pop = () => {
  const top = heap[0], k = heap.pop();
  if (heap.length) {
    let i = 0;
    for (;;) {
      let c = 2 * i + 1;
      if (c >= heap.length) break;
      if (c + 1 < heap.length && heap[c + 1] < heap[c]) c++;
      if (heap[c] >= k) break;
      heap[i] = heap[c];
      i = c;
    }
    heap[i] = k;
  }
  return top;
};
g[start] = 0;
push((h(start) * H + h(start)) * P + start);
let expanded = 0;
while (heap.length) {
  const k = pop();
  const x = k % P, hf = Math.floor(k / P), hx = hf % H, f = Math.floor(hf / H);
  if (closed[x] || f - hx !== g[x]) continue;
  closed[x] = 1;
  expanded++;
  if (x === goal) break;
  const r = Math.floor(x / cols), c = x % cols;
  for (const y of [r > 0 ? x - cols : -1, r + 1 < rows ? x + cols : -1, c > 0 ? x - 1 : -1, c + 1 < cols ? x + 1 : -1]) {
    if (y < 0 || !cost[y] || closed[y]) continue;
    const ng = g[x] + cost[y];
    if (ng < g[y]) {
      g[y] = ng;
      parent[y] = x;
      push(((ng + h(y)) * H + h(y)) * P + y);
    }
  }
}
if (!closed[goal]) {
  process.stdout.write(`unreachable\nexpanded ${expanded}\n`);
} else {
  const path = [];
  for (let y = goal; y !== start; y = parent[y]) {
    const d = y - parent[y];
    path.push(d === -cols ? "U" : d === cols ? "D" : d === -1 ? "L" : "R");
  }
  process.stdout.write(`cost ${g[goal]}\nexpanded ${expanded}\npath ${path.reverse().join("")}\n`);
}
