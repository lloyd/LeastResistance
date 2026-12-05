const lines = require("fs").readFileSync(0, "utf8").split("\n");
const a = [], out = [];
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, arg] = line.split(" ");
  if (op === "push") {
    a.push(+arg);
    let i = a.length - 1;
    while (i > 0 && a[(i - 1) >> 1] > a[i]) {
      const p = (i - 1) >> 1;
      [a[p], a[i]] = [a[i], a[p]];
      i = p;
    }
  } else if ((op === "pop" || op === "peek") && !a.length) out.push("empty");
  else if (op === "peek") out.push(a[0]);
  else if (op === "pop") {
    out.push(a[0]);
    const last = a.pop();
    if (a.length) {
      a[0] = last;
      for (let i = 0, c; (c = 2 * i + 1) < a.length; i = c) {
        if (c + 1 < a.length && a[c + 1] < a[c]) c++;
        if (a[c] >= a[i]) break;
        [a[c], a[i]] = [a[i], a[c]];
      }
    }
  } else if (op === "size") out.push(a.length);
  else out.push(["heap:", ...a].join(" "));
}
process.stdout.write(out.join("\n") + "\n");
