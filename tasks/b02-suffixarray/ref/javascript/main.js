const [nStr, s] = require("fs").readFileSync(0, "utf8").split("\n");
const n = +nStr;
let sa = Array.from({ length: n }, (_, i) => i);
let rank = Array.from(s, (c) => c.charCodeAt(0));
const key = new Array(n);
for (let k = 1; ; k *= 2) {
  // Byte values reach 122, so the multiplier must exceed both n and 123.
  for (let i = 0; i < n; i++) key[i] = rank[i] * (n + 128) + (i + k < n ? rank[i + k] + 1 : 0);
  sa.sort((a, b) => key[a] - key[b]);
  rank = new Array(n).fill(0);
  for (let i = 1; i < n; i++) rank[sa[i]] = rank[sa[i - 1]] + (key[sa[i]] !== key[sa[i - 1]] ? 1 : 0);
  if (rank[sa[n - 1]] === n - 1) break;
}
const lcp = new Array(n).fill(0);
for (let i = 0, h = 0; i < n; i++) {
  if (rank[i] === 0) {
    h = 0;
    continue;
  }
  const j = sa[rank[i] - 1];
  while (i + h < n && j + h < n && s[i + h] === s[j + h]) h++;
  lcp[rank[i]] = h;
  if (h > 0) h--;
}
const distinct = (n * (n + 1)) / 2 - lcp.reduce((a, b) => a + b, 0);
process.stdout.write(`${distinct}\n${sa.join(" ")}\n${lcp.join(" ")}\n`);
