const lines = require("fs").readFileSync(0, "latin1").split("\n");
const encode = lines[0] === "encode";
let syms, weight;
if (encode) {
  const count = new Map();
  for (const c of lines[1]) count.set(c, (count.get(c) || 0) + 1);
  syms = [...count.keys()].sort();
  weight = syms.map((c) => count.get(c));
} else {
  const rows = lines.slice(2, 2 + +lines[1]).map((r) => r.split(" ").map(Number));
  syms = rows.map(([b]) => String.fromCharCode(b));
  weight = rows.map(([, f]) => f);
}
const m = syms.length;
const kids = [];
const live = [...syms.keys()];
// live stays in id order, so the first minimum found has the smallest id.
const takeMin = () => {
  let best = 0;
  for (let i = 1; i < live.length; i++) if (weight[live[i]] < weight[live[best]]) best = i;
  return live.splice(best, 1)[0];
};
while (live.length > 1) {
  const x = takeMin();
  const y = takeMin();
  kids.push([x, y]);
  weight.push(weight[x] + weight[y]);
  live.push(weight.length - 1);
}
const code = kids.length ? new Array(weight.length).fill("") : ["0"];
for (let node = weight.length - 1; node >= m; node--) {
  const [x, y] = kids[node - m];
  code[x] = code[node] + "0";
  code[y] = code[node] + "1";
}

const out = [];
if (encode) {
  out.push(m);
  syms.forEach((c, i) => out.push(`${c.charCodeAt(0)} ${weight[i]} ${code[i]}`));
  const table = new Map(syms.map((c, i) => [c, code[i]]));
  const hex = [];
  let acc = 0, nb = 0, total = 0;
  for (const c of lines[1]) {
    for (const bit of table.get(c)) {
      acc = (acc << 1) | (bit === "1" ? 1 : 0);
      if (++nb === 8) {
        hex.push(acc.toString(16).padStart(2, "0"));
        acc = nb = 0;
      }
      total++;
    }
  }
  if (nb) hex.push((acc << (8 - nb)).toString(16).padStart(2, "0"));
  out.push(total, hex.join(""));
} else {
  const nbits = +lines[2 + m];
  const hex = lines[3 + m];
  const text = [];
  const root = weight.length - 1;
  let node = root;
  for (let i = 0; i < nbits; i++) {
    const bit = (parseInt(hex[i >> 2], 16) >> (3 - (i & 3))) & 1;
    if (!kids.length) {
      text.push(syms[0]);
      continue;
    }
    node = kids[node - m][bit];
    if (node < m) {
      text.push(syms[node]);
      node = root;
    }
  }
  out.push(text.join(""));
}
process.stdout.write(out.join("\n") + "\n");
