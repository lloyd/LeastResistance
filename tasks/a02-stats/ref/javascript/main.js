const d = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).map(Number);
const n = d[0];
let s = 0, mn = Infinity, mx = -Infinity;
for (let i = 1; i <= n; i++) {
  s += d[i];
  mn = Math.min(mn, d[i]);
  mx = Math.max(mx, d[i]);
}
const r = Math.floor((200 * Math.abs(s) + n) / (2 * n));
const mean = `${s < 0 && r > 0 ? "-" : ""}${Math.floor(r / 100)}.${String(r % 100).padStart(2, "0")}`;
process.stdout.write(`sum ${s}\nmin ${mn}\nmax ${mx}\nmean ${mean}\n`);
