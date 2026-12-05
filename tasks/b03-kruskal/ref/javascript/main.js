const t = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const [n, m] = t;
const ord = Array.from({ length: m }, (_, i) => i);
const w = (i) => t[4 + 3 * i];
ord.sort((i, j) => w(i) - w(j) || i - j);
const parent = Int32Array.from({ length: n + 1 }, (_, v) => v);
const size = new Int32Array(n + 1).fill(1);
const find = (x) => {
  let r = x;
  while (parent[r] !== r) r = parent[r];
  while (parent[x] !== r) {
    const next = parent[x];
    parent[x] = r;
    x = next;
  }
  return r;
};
let total = 0;
const chosen = [];
for (const i of ord) {
  let a = find(t[2 + 3 * i]), b = find(t[3 + 3 * i]);
  if (a === b) continue;
  if (size[a] < size[b] || (size[a] === size[b] && a > b)) [a, b] = [b, a];
  parent[b] = a;
  size[a] += size[b];
  total += w(i);
  chosen.push(i + 1);
}
const edges = ["edges", ...chosen].join(" ");
process.stdout.write(`weight ${total}\ncomponents ${n - chosen.length}\n${edges}\nparent ${parent.slice(1).join(" ")}\n`);
