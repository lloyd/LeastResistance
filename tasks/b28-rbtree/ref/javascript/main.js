const lines = require("fs").readFileSync(0, "utf8").split("\n");
// Node 0 is the black nil sentinel; deletion fixup reads and writes its parent.
const key = [0], L = [0], R = [0], P = [0], S = [0], red = [false];
const C = [L, R];
let root = 0;

function rotate(x, d) {
  const a = C[1 - d], b = C[d];
  const y = a[x], m = b[y], p = P[x];
  a[x] = m;
  if (m) P[m] = x;
  P[y] = p;
  if (!p) root = y;
  else if (L[p] === x) L[p] = y;
  else R[p] = y;
  b[y] = x;
  P[x] = y;
  S[y] = S[x];
  S[x] = S[L[x]] + S[R[x]] + 1;
}

function find(k) {
  let x = root;
  while (x && key[x] !== k) x = k < key[x] ? L[x] : R[x];
  return x;
}

function transplant(u, v) {
  const p = P[u];
  if (!p) root = v;
  else if (L[p] === u) L[p] = v;
  else R[p] = v;
  P[v] = p;
}

function insert(k) {
  if (find(k)) return;
  let z = key.length, p = 0;
  for (let x = root; x; x = k < key[x] ? L[x] : R[x]) {
    S[x]++;
    p = x;
  }
  key.push(k); L.push(0); R.push(0); P.push(p); S.push(1); red.push(true);
  if (!p) root = z;
  else if (k < key[p]) L[p] = z;
  else R[p] = z;
  while (red[P[z]]) {
    const q = P[z], g = P[q], d = L[g] === q ? 0 : 1, y = C[1 - d][g];
    if (red[y]) {
      red[q] = red[y] = false;
      red[g] = true;
      z = g;
    } else {
      if (z === C[1 - d][q]) {
        z = q;
        rotate(z, d);
      }
      red[P[z]] = false;
      red[P[P[z]]] = true;
      rotate(P[P[z]], 1 - d);
    }
  }
  red[root] = false;
}

function remove(k) {
  const z = find(k);
  if (!z) return;
  let y = z, x;
  if (L[z] && R[z]) for (y = R[z]; L[y];) y = L[y];
  for (let a = P[y]; a; a = P[a]) S[a]--;
  const black = !red[y];
  if (!L[z] || !R[z]) {
    x = L[z] || R[z];
    transplant(z, x);
  } else {
    x = R[y];
    if (P[y] === z) P[x] = y;
    else {
      transplant(y, x);
      R[y] = R[z];
      P[R[y]] = y;
    }
    transplant(z, y);
    L[y] = L[z];
    P[L[y]] = y;
    red[y] = red[z];
    S[y] = S[z];
  }
  if (!black) return;
  while (x !== root && !red[x]) {
    const p = P[x], d = x === L[p] ? 0 : 1;
    let w = C[1 - d][p];
    if (red[w]) {
      red[w] = false;
      red[p] = true;
      rotate(p, d);
      w = C[1 - d][p];
    }
    if (!red[L[w]] && !red[R[w]]) {
      red[w] = true;
      x = p;
    } else {
      if (!red[C[1 - d][w]]) {
        red[C[d][w]] = false;
        red[w] = true;
        rotate(w, 1 - d);
        w = C[1 - d][p];
      }
      red[w] = red[p];
      red[p] = false;
      red[C[1 - d][w]] = false;
      rotate(p, d);
      x = root;
    }
  }
  red[x] = false;
}

const out = [];
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, arg] = line.split(" ");
  let v = +arg;
  if (op === "insert") insert(v);
  else if (op === "delete") remove(v);
  else if (op === "rank") {
    let r = 0;
    for (let x = root; x;) {
      if (key[x] < v) {
        r += S[L[x]] + 1;
        x = R[x];
      } else x = L[x];
    }
    out.push(r);
  } else if (op === "select") {
    if (v > S[root]) {
      out.push("none");
      continue;
    }
    let x = root;
    while (v !== S[L[x]] + 1) {
      if (v <= S[L[x]]) x = L[x];
      else {
        v -= S[L[x]] + 1;
        x = R[x];
      }
    }
    out.push(key[x]);
  } else {
    const parts = ["tree:"], st = root ? [root] : [];
    while (st.length) {
      const x = st.pop();
      parts.push(key[x] + (red[x] ? "R" : "B"));
      if (R[x]) st.push(R[x]);
      if (L[x]) st.push(L[x]);
    }
    out.push(parts.join(" "));
  }
}
process.stdout.write(out.join("\n") + "\n");
