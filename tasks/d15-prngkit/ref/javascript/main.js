const M = (1n << 64n) - 1n;
const JUMP = [0x180ec6d33cfd0aban, 0xd5a61266f0c9392cn, 0xa9582618e03fc9aan, 0x39abdc4529b1661cn];
// Numbers lose integers above 2^53, so every word is a BigInt kept in 0..2^64-1.
const rotl = (x, k) => ((x << k) | (x >> (64n - k))) & M;
const signed = (x) => BigInt.asIntN(64, x);

// Hashes the raw input bytes, which are already the UTF-8 encoding.
const fnv = (bytes) => {
  let h = 0xcbf29ce484222325n;
  for (const c of bytes) h = ((h ^ BigInt(c)) * 0x100000001b3n) & M;
  return h;
};

let s = [];
const seed = (x) => {
  s = [];
  for (let i = 0; i < 4; i++) {
    x = (x + 0x9e3779b97f4a7c15n) & M;
    let z = ((x ^ (x >> 30n)) * 0xbf58476d1ce4e5b9n) & M;
    z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M;
    s.push(z ^ (z >> 31n));
  }
};
const next = () => {
  const result = (rotl((s[1] * 5n) & M, 7n) * 9n) & M;
  const t = (s[1] << 17n) & M;
  s[2] ^= s[0];
  s[3] ^= s[1];
  s[1] ^= s[2];
  s[0] ^= s[3];
  s[2] ^= t;
  s[3] = rotl(s[3], 45n);
  return result;
};
const jump = () => {
  const acc = [0n, 0n, 0n, 0n];
  for (const word of JUMP) {
    for (let b = 0n; b < 64n; b++) {
      if ((word >> b) & 1n) for (let i = 0; i < 4; i++) acc[i] ^= s[i];
      next();
    }
  }
  s = acc;
};
const range = (lo, hi) => {
  const span = (hi - lo + 1n) & M;
  if (span === 0n) return signed(next());
  let m = next() * span;
  if ((m & M) < span) {
    const t = ((1n << 64n) - span) % span;
    while ((m & M) < t) m = next() * span;
  }
  return signed(lo + (m >> 64n));
};

const data = require("fs").readFileSync(0);
const lines = [];
for (let start = 0; start < data.length; ) {
  let end = data.indexOf(10, start);
  if (end < 0) end = data.length;
  lines.push(data.subarray(start, end));
  start = end + 1;
}
const ascii = (b) => String.fromCharCode(...b);
seed(BigInt(ascii(lines[0])));
const out = [];
for (const line of lines.slice(2, 2 + Number(ascii(lines[1])))) {
  const sp = line.indexOf(32);
  const op = ascii(sp < 0 ? line : line.subarray(0, sp));
  const arg = sp < 0 ? line.subarray(line.length) : line.subarray(sp + 1);
  if (op === "next") {
    const r = [];
    for (let i = Number(ascii(arg)); i > 0; i--) r.push(signed(next()));
    out.push(r.join(" "));
  } else if (op === "hash") out.push(String(fnv(arg)));
  else if (op === "reseed") seed(fnv(arg));
  else if (op === "jump") jump();
  else if (op === "range") {
    const [lo, hi] = ascii(arg).split(" ").map(BigInt);
    out.push(String(range(lo, hi)));
  } else {
    const k = Number(ascii(arg));
    const a = Array.from({ length: k }, (_, i) => i);
    for (let i = k - 1; i > 0; i--) {
      const j = Number(range(0n, BigInt(i)));
      [a[i], a[j]] = [a[j], a[i]];
    }
    out.push(a.join(" "));
  }
}
process.stdout.write(out.map((l) => l + "\n").join(""));
