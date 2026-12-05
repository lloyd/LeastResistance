const d = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const n = d[0];
const bound = (x, le) => {
  let lo = 1, hi = n + 1;
  while (lo < hi) {
    const m = (lo + hi) >> 1;
    if (d[m] < x || (le && d[m] === x)) lo = m + 1;
    else hi = m;
  }
  return lo - 1;
};
const out = [];
for (const x of d.slice(n + 2)) out.push(`${bound(x, false)} ${bound(x, true)}`);
process.stdout.write(out.join("\n") + "\n");
