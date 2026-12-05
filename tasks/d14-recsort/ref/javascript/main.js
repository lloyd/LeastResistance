// JS strings compare by UTF-16 code unit, which puts U+10000 and above before U+E000-U+FFFF.
// Moving surrogates above that block restores code point (= UTF-8 byte) order.
const unit = (c) => (c >= 0xd800 && c <= 0xdfff ? c + 0x2000 : c >= 0xe000 ? c - 0x800 : c);
const cmpStr = (a, b) => {
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i++) {
    const x = a.charCodeAt(i), y = b.charCodeAt(i);
    if (x !== y) return unit(x) - unit(y);
  }
  return a.length - b.length;
};
const cmpNum = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

const KEYS = {
  s: [(f) => f, cmpStr],
  i: [(f) => f.replace(/[A-Z]/g, (c) => c.toLowerCase()), cmpStr],
  n: [(f) => BigInt(f), cmpNum],
  f: [(f) => Number(f), cmpNum],
  l: [(f) => [...f].length, cmpNum],
};

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const n = Number(lines[0]);
const keys = lines[1].split(",").map((k) => {
  const [, col, typ, desc] = k.match(/^(\d+)([a-z])(-?)$/);
  return { col: Number(col) - 1, conv: KEYS[typ][0], cmp: KEYS[typ][1], sign: desc ? -1 : 1 };
});
const recs = lines.slice(2, 2 + n).map((line) => {
  const fields = line.split("|");
  return { line, vals: keys.map((k) => k.conv(fields[k.col])) };
});
// Array.prototype.sort is stable, so ties keep input order.
recs.sort((a, b) => {
  for (let j = 0; j < keys.length; j++) {
    const c = keys[j].cmp(a.vals[j], b.vals[j]);
    if (c !== 0) return keys[j].sign * c;
  }
  return 0;
});
process.stdout.write(recs.map((r) => r.line + "\n").join(""));
