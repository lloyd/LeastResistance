// Strings are UTF-16: spreading a string yields whole code points, indexing yields code units.
const cps = (s) => [...s];
const utf8Len = (cp) => {
  const c = cp.codePointAt(0);
  return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
};
const mapAscii = (s, re, d) => s.replace(re, (c) => String.fromCharCode(c.charCodeAt(0) + d));

const run = (cmd) => {
  const tab = cmd.indexOf("\t");
  const [op, a, b] = cmd.slice(0, tab).split(" ");
  const text = cmd.slice(tab + 1);
  const i = Number(a), k = Number(b);
  switch (op) {
    case "len":
      return `${cps(text).reduce((n, c) => n + utf8Len(c), 0)} ${cps(text).length} ${text.length}`;
    case "rev":
      return cps(text).reverse().join("");
    case "upper":
      return mapAscii(text, /[a-z]/g, -32);
    case "lower":
      return mapAscii(text, /[A-Z]/g, 32);
    case "sub":
      return cps(text).slice(i, i + k).join("");
    case "trunc": {
      let used = 0, units = 0;
      for (const c of text) {
        used += utf8Len(c);
        if (used > i) break;
        units += c.length;
      }
      return text.slice(0, units);
    }
    case "at": {
      const all = cps(text);
      return i < all.length ? "U+" + all[i].codePointAt(0).toString(16).toUpperCase().padStart(4, "0") : "none";
    }
    case "pad":
      return ".".repeat(Math.max(0, i - cps(text).length)) + text;
    default: {
      const sep = text.indexOf("\t");
      const at = text.slice(sep + 1).indexOf(text.slice(0, sep));
      return String(at < 0 ? -1 : cps(text.slice(sep + 1, sep + 1 + at)).length);
    }
  }
};

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = lines.slice(1, 1 + Number(lines[0])).map(run);
process.stdout.write(out.join("\n") + "\n");
