const input = require("fs").readFileSync(0, "latin1");
const nl = input.indexOf("\n");
const counts = new Map();
for (const w of input.slice(nl + 1).toLowerCase().match(/[a-z]+/g)) counts.set(w, (counts.get(w) || 0) + 1);
const top = [...counts].sort((a, b) => b[1] - a[1] || (a[0] < b[0] ? -1 : 1)).slice(0, +input.slice(0, nl));
process.stdout.write(top.map(([w, c]) => `${w} ${c}\n`).join(""));
