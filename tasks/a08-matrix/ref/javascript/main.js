const d = require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean);
const [r, c, k] = d.slice(0, 3).map(Number);
let m = [];
for (let i = 0; i < r; i++) m.push(d.slice(3 + i * c, 3 + (i + 1) * c));
for (let t = 0; t < k % 4; t++) m = m[0].map((_, j) => m.map((row) => row[j]).reverse());
const s = [];
let top = 0, bot = m.length - 1, lef = 0, rig = m[0].length - 1;
while (top <= bot && lef <= rig) {
  for (let j = lef; j <= rig; j++) s.push(m[top][j]);
  for (let i = top + 1; i <= bot; i++) s.push(m[i][rig]);
  if (top < bot) for (let j = rig - 1; j >= lef; j--) s.push(m[bot][j]);
  if (lef < rig) for (let i = bot - 1; i > top; i--) s.push(m[i][lef]);
  top++, bot--, lef++, rig--;
}
process.stdout.write(m.map((row) => row.join(" ")).join("\n") + "\n" + s.join(" ") + "\n");
