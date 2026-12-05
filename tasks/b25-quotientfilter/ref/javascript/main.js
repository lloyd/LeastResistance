const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [qbits, rbits, ops] = lines[0].split(" ").map(Number);
const M64 = (1n << 64n) - 1n, n = 1 << qbits;
// Remainders can reach 2^63, past exact Number range, so they stay BigInt.
const fingerprint = (key) => {
  let z = (BigInt(key) + 0x9e3779b97f4a7c15n) & M64;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  const fp = (z ^ (z >> 31n)) >> BigInt(64 - qbits - rbits);
  return [Number(fp >> BigInt(rbits)), fp & ((1n << BigInt(rbits)) - 1n)];
};
const next = (i) => (i + 1) & (n - 1);

class Filter {
  constructor() {
    this.count = 0;
    this.occ = new Uint8Array(n);
    this.cont = new Uint8Array(n);
    this.shf = new Uint8Array(n);
    this.rem = new BigInt64Array(n);
  }

  used(i) {
    return this.occ[i] | this.cont[i] | this.shf[i];
  }

  runStart(x) {
    let b = x;
    while (this.shf[b]) b = (b - 1) & (n - 1);
    let s = b;
    while (b !== x) {
      do s = next(s); while (this.cont[s]);
      do b = next(b); while (!this.occ[b]);
    }
    return s;
  }

  lookup(x, v) {
    if (!this.occ[x]) return false;
    let p = this.runStart(x);
    do if (this.rem[p] === v) return true; while (this.cont[(p = next(p))]);
    return false;
  }

  insert(x, v) {
    if (!this.used(x)) {
      this.occ[x] = 1;
      this.rem[x] = v;
      this.count++;
      return true;
    }
    const had = this.occ[x];
    this.occ[x] = 1;
    const s = this.runStart(x);
    let p = s;
    if (had) {
      while (this.rem[p] < v && this.cont[next(p)]) p = next(p);
      if (this.rem[p] === v) return false;
      if (this.rem[p] < v) p = next(p);
    }
    let [rem, cont, shf] = [v, had && p !== s ? 1 : 0, p !== x ? 1 : 0];
    for (let i = p; ; i = next(i)) {
      const empty = !this.used(i);
      [rem, this.rem[i], cont, this.cont[i], this.shf[i]] = [this.rem[i], rem, this.cont[i], cont, shf];
      shf = 1;
      if (empty) break;
    }
    if (had && p === s) this.cont[next(s)] = 1;
    this.count++;
    return true;
  }

  fingerprints() {
    const out = [];
    for (let x = 0; x < n; x++) {
      if (!this.occ[x]) continue;
      let p = this.runStart(x);
      do out.push([x, this.rem[p]]); while (this.cont[(p = next(p))]);
    }
    return out;
  }
}

const filters = { A: new Filter(), B: new Filter() }, out = [];
for (const line of lines.slice(1, ops + 1)) {
  const [op, f, arg] = line.split(" ");
  const flt = filters[f];
  if (op === "insert") out.push(flt.insert(...fingerprint(arg)) ? "ok" : "dup");
  else if (op === "lookup") out.push(flt.lookup(...fingerprint(arg)) ? "yes" : "no");
  else if (op === "merge") out.push(filters[arg].fingerprints().filter(([x, v]) => flt.insert(x, v)).length);
  else if (op === "count") out.push(flt.count);
  else {
    const cells = [];
    for (let i = 0; i < n; i++) {
      cells.push(flt.used(i) ? `${flt.occ[i]}${flt.cont[i]}${flt.shf[i]}:${flt.rem[i]}` : ".");
    }
    out.push(`${f}: ${cells.join(" ")}`);
  }
}
process.stdout.write(out.map((s) => s + "\n").join(""));
