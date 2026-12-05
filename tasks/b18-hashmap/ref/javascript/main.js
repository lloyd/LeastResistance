const lines = require("fs").readFileSync(0, "utf8").split("\n");
const M64 = (1n << 64n) - 1n;
const mix64 = (x) => {
  let z = (x + 0x9e3779b97f4a7c15n) & M64;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  return z ^ (z >> 31n);
};
// A slot holds undefined (empty), null (tombstone) or [key, value] with BigInt key.
const home = (k, m) => Number(mix64(k & M64) & BigInt(m - 1));
const place = (slots, e) => {
  for (let i = home(e[0], slots.length), j = 1; ; i = (i + j++) & (slots.length - 1)) {
    if (slots[i] === undefined) {
      slots[i] = e;
      return;
    }
  }
};
let slots = new Array(8).fill(undefined), live = 0, tomb = 0;
const out = [];
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, a, b] = line.split(" ");
  if (op === "dump") {
    const cells = slots.map((s) => (s === undefined ? "." : s === null ? "#" : `${s[0]}=${s[1]}`));
    out.push(`size ${slots.length} live ${live} tomb ${tomb}: ${cells.join(" ")}`);
    continue;
  }
  const k = BigInt(a), m = slots.length;
  let i = home(k, m), first = -1;
  for (let j = 1; slots[i] !== undefined && !(slots[i] && slots[i][0] === k); i = (i + j++) & (m - 1)) {
    if (slots[i] === null && first < 0) first = i;
  }
  const s = slots[i];
  if (op === "get") out.push(s ? s[1] : "missing");
  else if (op === "del") {
    if (s) {
      slots[i] = null;
      live--;
      tomb++;
    }
    out.push(s ? "deleted" : "missing");
  } else if (s) {
    s[1] = b;
    out.push("updated");
  } else {
    if (4 * (live + tomb + 1) > 3 * m) {
      let size = 8;
      while (size < 2 * (live + 1)) size *= 2;
      const old = slots;
      slots = new Array(size).fill(undefined);
      tomb = 0;
      for (const e of old) if (e) place(slots, e);
      place(slots, [k, b]);
    } else {
      if (first >= 0) {
        i = first;
        tomb--;
      }
      slots[i] = [k, b];
    }
    live++;
    out.push("inserted");
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
