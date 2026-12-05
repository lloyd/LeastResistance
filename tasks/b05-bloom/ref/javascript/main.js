const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [m, k, q] = lines[0].split(" ").map(Number);
const M64 = (1n << 64n) - 1n, bm = BigInt(m);
const positions = (word) => {
  let h1 = 0xcbf29ce484222325n;
  for (let i = 0; i < word.length; i++) h1 = ((h1 ^ BigInt(word.charCodeAt(i))) * 0x100000001b3n) & M64;
  let z = (h1 + 0x9e3779b97f4a7c15n) & M64;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  const h2 = z ^ (z >> 31n) | 1n;
  const ps = [];
  for (let i = 0n; i < k; i++) ps.push(Number(((h1 + i * h2) & M64) % bm));
  return ps;
};
const bits = new Uint8Array((m + 7) >> 3), out = [];
let ones = 0;
for (const line of lines.slice(1, q + 1)) {
  const [op, word] = line.split(" ");
  if (op === "add") {
    let fresh = 0;
    for (const p of positions(word)) {
      if (!((bits[p >> 3] >> (p & 7)) & 1)) {
        bits[p >> 3] |= 1 << (p & 7);
        fresh++;
      }
    }
    ones += fresh;
    out.push(fresh);
  } else if (op === "query") {
    out.push(positions(word).every((p) => (bits[p >> 3] >> (p & 7)) & 1) ? "maybe" : "no");
  } else if (op === "count") out.push(ones);
  else out.push(Array.from(bits, (b) => b.toString(16).padStart(2, "0")).join(""));
}
process.stdout.write(out.map((s) => s + "\n").join(""));
