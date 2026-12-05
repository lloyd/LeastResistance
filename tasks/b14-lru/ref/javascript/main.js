const lines = require("fs").readFileSync(0, "utf8").split("\n");
let [cap, q] = lines[0].split(" ").map(Number);
// Keys beyond 2^53 collide as Numbers, so the map is keyed by the decimal text.
// Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
const keys = [""], vals = [0n], prv = [0], nxt = [0];
const where = new Map(), out = [];
const unlink = (i) => {
  nxt[prv[i]] = nxt[i];
  prv[nxt[i]] = prv[i];
};
const toFront = (i) => {
  prv[i] = 0;
  nxt[i] = nxt[0];
  prv[nxt[0]] = i;
  nxt[0] = i;
};
const evict = () => {
  while (where.size > cap) {
    const i = prv[0];
    unlink(i);
    where.delete(keys[i]);
    out.push(`evict ${keys[i]} ${vals[i]}`);
  }
};
for (const line of lines.slice(1, q + 1)) {
  const [op, k, v] = line.split(" ");
  if (op === "put") {
    let i = where.get(k);
    if (i === undefined) {
      i = keys.length;
      where.set(k, i);
      keys.push(k);
      vals.push(BigInt(v));
      prv.push(0);
      nxt.push(0);
    } else {
      vals[i] = BigInt(v);
      unlink(i);
    }
    toFront(i);
    evict();
  } else if (op === "cap") {
    cap = Number(k);
    evict();
  } else if (op === "dump") {
    const parts = ["cache:"];
    for (let i = nxt[0]; i; i = nxt[i]) parts.push(`${keys[i]}=${vals[i]}`);
    out.push(parts.join(" "));
  } else {
    const i = where.get(k);
    if (i === undefined) out.push("miss");
    else if (op === "del") {
      unlink(i);
      where.delete(k);
      out.push("deleted");
    } else {
      if (op === "add") vals[i] += BigInt(v);
      if (op !== "peek") {
        unlink(i);
        toFront(i);
      }
      out.push(String(vals[i]));
    }
  }
}
process.stdout.write(out.map((s) => s + "\n").join(""));
