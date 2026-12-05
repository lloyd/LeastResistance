const lines = require("fs").readFileSync(0, "utf8").split("\n");
const MAXLEVEL = 8;
const [seed, q] = lines[0].split(" ");
// The generator needs exact unsigned 64-bit arithmetic, which Number cannot hold.
let state = BigInt(seed);
const u64 = (x) => BigInt.asUintN(64, x);
function draw() {
  state = u64(state + 0x9E3779B97F4A7C15n);
  let z = state;
  z = u64((z ^ (z >> 30n)) * 0xBF58476D1CE4E5B9n);
  z = u64((z ^ (z >> 27n)) * 0x94D049BB133111EBn);
  return z ^ (z >> 31n);
}

// Node 0 is the head; a link to 0 marks the end of a list.
const key = [0], next = [new Array(MAXLEVEL).fill(0)];
const out = [];
for (const line of lines.slice(1, +q + 1)) {
  const [op, arg] = line.split(" ");
  if (op === "dump") {
    let h = MAXLEVEL;
    while (h && !next[0][h - 1]) h--;
    if (!h) out.push("empty");
    for (let lv = h - 1; lv >= 0; lv--) {
      const parts = [`L${lv + 1}:`];
      for (let x = next[0][lv]; x; x = next[x][lv]) parts.push(key[x]);
      out.push(parts.join(" "));
    }
    continue;
  }
  const k = +arg, upd = [];
  let x = 0, steps = 0;
  // Levels above the height are empty, so walking them adds no moves.
  for (let lv = MAXLEVEL - 1; lv >= 0; lv--) {
    for (; next[x][lv] && key[next[x][lv]] < k; steps++) x = next[x][lv];
    upd[lv] = x;
  }
  const y = next[x][0], found = y !== 0 && key[y] === k;
  if (op === "search") out.push(`${found ? "yes" : "no"} ${steps}`);
  else if (op === "insert" && !found) {
    let level = 1;
    while (level < MAXLEVEL && draw() >> 63n) level++;
    const n = key.length;
    key.push(k);
    next.push(upd.slice(0, level).map((u, lv) => next[u][lv]));
    for (let lv = 0; lv < level; lv++) next[upd[lv]][lv] = n;
  } else if (op === "delete" && found) {
    next[y].forEach((n, lv) => { next[upd[lv]][lv] = n; });
  }
}
process.stdout.write(out.join("\n") + "\n");
