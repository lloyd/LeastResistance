const tok = require("fs").readFileSync(0, "utf8").split(/\s+/);
const p = Number(tok[0]), n = Number(tok[1]), m = Number(tok[2]);
const P = BigInt(p);
// Residues reach 2^31, so a product reaches 2^62, past the 2^53 a Number holds exactly; split one factor.
const mulmod = (a, b) => (((a * (b >>> 16)) % p) * 65536 + a * (b & 0xffff)) % p;
const power = (b, e) => {
  let r = 1;
  for (; e > 0; e = Math.floor(e / 2), b = mulmod(b, b)) if (e % 2) r = mulmod(r, b);
  return r;
};
let t = 3;
const a = [];
for (let i = 0; i < n; i++) {
  const row = [];
  for (let j = 0; j <= m; j++) row.push(Number(((BigInt(tok[t++]) % P) + P) % P));
  a.push(row);
}
const piv = [];
for (let c = 0; c <= m; c++) {
  const r = piv.length;
  let k = r;
  while (k < n && a[k][c] === 0) k++;
  if (k === n) continue;
  [a[k], a[r]] = [a[r], a[k]];
  const inv = power(a[r][c], p - 2);
  a[r] = a[r].map((v) => mulmod(v, inv));
  for (let i = 0; i < n; i++) {
    const f = a[i][c];
    if (i !== r && f) a[i] = a[i].map((v, j) => (v - mulmod(f, a[r][j]) + p) % p);
  }
  piv.push(c);
}
const rank = piv.length;
const out = [];
if (rank > 0 && piv[rank - 1] === m) out.push(`rank ${rank - 1}`, "none");
else {
  out.push(`rank ${rank}`, rank === m ? "unique" : "many");
  const x = new Array(m).fill(0);
  piv.forEach((c, i) => (x[c] = a[i][m]));
  out.push(x.join(" "));
  for (let f = 0; f < m; f++) {
    if (piv.includes(f)) continue;
    const v = new Array(m).fill(0);
    v[f] = 1;
    piv.forEach((c, i) => (v[c] = (p - a[i][f]) % p));
    out.push(v.join(" "));
  }
}
process.stdout.write(out.join("\n") + "\n");
