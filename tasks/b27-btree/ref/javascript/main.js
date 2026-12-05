const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [t, q] = lines[0].split(" ").map(Number);
let root = { keys: [], kids: [] };

const below = (x, k) => {
  let i = 0;
  while (i < x.keys.length && x.keys[i] < k) i++;
  return i;
};

function find(k) {
  for (let x = root; ; x = x.kids[below(x, k)]) {
    if (x.keys.includes(k)) return true;
    if (!x.kids.length) return false;
  }
}

function split(x, j) {
  const c = x.kids[j];
  const r = { keys: c.keys.splice(t), kids: c.kids.length ? c.kids.splice(t) : [] };
  x.keys.splice(j, 0, c.keys.pop());
  x.kids.splice(j + 1, 0, r);
}

function insert(k) {
  if (root.keys.length === 2 * t - 1) {
    root = { keys: [], kids: [root] };
    split(root, 0);
  }
  let x = root;
  while (x.kids.length) {
    let j = below(x, k);
    if (x.kids[j].keys.length === 2 * t - 1) {
      split(x, j);
      if (k > x.keys[j]) j++;
    }
    x = x.kids[j];
  }
  x.keys.splice(below(x, k), 0, k);
}

function merge(x, j) {
  const a = x.kids[j], b = x.kids[j + 1];
  a.keys.push(...x.keys.splice(j, 1), ...b.keys);
  a.kids.push(...b.kids);
  x.kids.splice(j + 1, 1);
  return a;
}

function remove(k) {
  let x = root;
  for (;;) {
    const j = below(x, k);
    if (x.keys[j] === k) {
      if (!x.kids.length) {
        x.keys.splice(j, 1);
        break;
      }
      const y = x.kids[j], z = x.kids[j + 1];
      if (y.keys.length >= t) {
        let w = y;
        while (w.kids.length) w = w.kids[w.kids.length - 1];
        k = x.keys[j] = w.keys[w.keys.length - 1];
        x = y;
      } else if (z.keys.length >= t) {
        let w = z;
        while (w.kids.length) w = w.kids[0];
        k = x.keys[j] = w.keys[0];
        x = z;
      } else x = merge(x, j);
      continue;
    }
    let c = x.kids[j];
    if (c.keys.length === t - 1) {
      const l = x.kids[j - 1], r = x.kids[j + 1];
      if (l && l.keys.length >= t) {
        c.keys.unshift(x.keys[j - 1]);
        x.keys[j - 1] = l.keys.pop();
        if (l.kids.length) c.kids.unshift(l.kids.pop());
      } else if (r && r.keys.length >= t) {
        c.keys.push(x.keys[j]);
        x.keys[j] = r.keys.shift();
        if (r.kids.length) c.kids.push(r.kids.shift());
      } else c = merge(x, r ? j : j - 1);
    }
    x = c;
  }
  if (!root.keys.length && root.kids.length) root = root.kids[0];
}

const out = [];
for (const line of lines.slice(1, q + 1)) {
  const [op, arg] = line.split(" ");
  const k = +arg;
  if (op === "dump") {
    const parts = [], st = [root];
    while (st.length) {
      const x = st.pop();
      parts.push("[" + x.keys.join(" ") + "]");
      for (let i = x.kids.length - 1; i >= 0; i--) st.push(x.kids[i]);
    }
    out.push(parts.join(" "));
  } else if (op === "find") out.push(find(k) ? "yes" : "no");
  else if (op === "insert" && !find(k)) insert(k);
  else if (op === "delete" && find(k)) remove(k);
}
process.stdout.write(out.join("\n") + "\n");
