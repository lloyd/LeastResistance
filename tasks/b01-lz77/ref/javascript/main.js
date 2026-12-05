const lines = require("fs").readFileSync(0, "utf8").split("\n");
const [mode, w, mx] = lines[0].split(" ");
const out = [];
if (mode === "compress") {
  const s = lines[1];
  const n = s.length;
  for (let i = 0; i < n; ) {
    const cap = Math.min(+mx, n - 1 - i);
    let best = 0, off = 0;
    for (let j = i - 1; j >= Math.max(0, i - +w) && best < cap; j--) {
      let k = 0;
      while (k < cap && s[j + k] === s[i + k]) k++;
      if (k > best) [best, off] = [k, i - j];
    }
    out.push(`${off} ${best} ${s[i + best]}`);
    i += best + 1;
  }
  out.unshift(out.length);
} else {
  const text = [];
  for (const line of lines.slice(2, 2 + +lines[1])) {
    const [off, len, c] = line.split(" ");
    for (let t = 0; t < +len; t++) text.push(text[text.length - off]);
    text.push(c);
  }
  out.push(text.join(""));
}
process.stdout.write(out.join("\n") + "\n");
