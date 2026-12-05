const h = (n) => (n ? n.h : 0);
const cmp = (n, lo, hi) => (lo !== n.lo ? lo - n.lo : hi - n.hi);

function fix(n) {
  n.h = 1 + Math.max(h(n.l), h(n.r));
  n.max = Math.max(n.hi, n.l ? n.l.max : n.hi, n.r ? n.r.max : n.hi);
}

function rotRight(n) {
  const x = n.l;
  [n.l, x.r] = [x.r, n];
  fix(n);
  fix(x);
  return x;
}

function rotLeft(n) {
  const x = n.r;
  [n.r, x.l] = [x.l, n];
  fix(n);
  fix(x);
  return x;
}

function balance(n) {
  fix(n);
  const b = h(n.l) - h(n.r);
  if (b > 1) {
    if (h(n.l.l) < h(n.l.r)) n.l = rotLeft(n.l);
    return rotRight(n);
  }
  if (b < -1) {
    if (h(n.r.r) < h(n.r.l)) n.r = rotRight(n.r);
    return rotLeft(n);
  }
  return n;
}

function insert(n, lo, hi) {
  if (!n) return { lo, hi, max: hi, h: 1, l: null, r: null };
  if (cmp(n, lo, hi) < 0) n.l = insert(n.l, lo, hi);
  else n.r = insert(n.r, lo, hi);
  return balance(n);
}

function remove(n, lo, hi) {
  const c = cmp(n, lo, hi);
  if (c < 0) n.l = remove(n.l, lo, hi);
  else if (c > 0) n.r = remove(n.r, lo, hi);
  else if (!n.l) return n.r;
  else if (!n.r) return n.l;
  else {
    let s = n.r;
    while (s.l) s = s.l;
    [n.lo, n.hi] = [s.lo, s.hi];
    n.r = remove(n.r, s.lo, s.hi);
  }
  return balance(n);
}

function contains(n, lo, hi) {
  while (n && cmp(n, lo, hi) !== 0) n = cmp(n, lo, hi) < 0 ? n.l : n.r;
  return n !== null;
}

function query(n, a, b, out) {
  if (!n || n.max < a) return out;
  query(n.l, a, b, out);
  if (n.lo <= b) {
    if (n.hi >= a) out.push(`${n.lo},${n.hi}`);
    query(n.r, a, b, out);
  }
  return out;
}

function pre(n, out) {
  if (n) {
    out.push(`${n.lo},${n.hi},${n.max}`);
    pre(n.l, out);
    pre(n.r, out);
  }
  return out;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = [];
let root = null, size = 0;
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, ...args] = line.split(" ");
  const [x, y] = args.map(Number);
  if (op === "insert" || op === "delete") {
    const has = contains(root, x, y);
    if (op === "insert") {
      if (!has) [root, size] = [insert(root, x, y), size + 1];
      out.push(has ? "exists" : "added");
    } else {
      if (has) [root, size] = [remove(root, x, y), size - 1];
      out.push(has ? "deleted" : "missing");
    }
  } else if (op === "stab" || op === "overlap") {
    const res = query(root, x, op === "stab" ? x : y, []);
    out.push(res.length ? res.join(" ") : "none");
  } else if (op === "size") out.push(size);
  else out.push(pre(root, ["tree:"]).join(" "));
}
process.stdout.write(out.join("\n") + "\n");
