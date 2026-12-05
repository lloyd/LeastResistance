const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = [];
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, s] = line.split(" ");
  if (op === "E") out.push(s.replace(/([A-Za-z])\1*/g, (m, c) => m.length + c));
  else out.push(s.replace(/(\d+)(\D)/g, (_, n, c) => c.repeat(+n)));
}
process.stdout.write(out.join("\n") + "\n");
