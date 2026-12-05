"use strict";
// latin1 maps each byte to one character, so string indices are byte offsets.
const s = require("fs").readFileSync(0, "latin1");

class Fail extends Error {
  constructor(i, msg) {
    const line = s.slice(0, i).split("\n").length;
    super(`error at line ${line}, column ${i - s.lastIndexOf("\n", i - 1)}: ${msg}`);
  }
}

const encode = (f, alone) =>
  (alone && f === "") || /[,"\r\n]/.test(f) ? `"${f.replaceAll('"', '""')}"` : f;

function parse() {
  const out = [];
  let i = 0, width = -1;
  while (i < s.length) {
    const start = i, fields = [];
    for (;;) {
      let field = "";
      if (s[i] === '"') {
        const q = i++;
        for (;;) {
          const j = s.indexOf('"', i);
          if (j < 0) throw new Fail(q, "unterminated quoted field");
          field += s.slice(i, j);
          i = j + 1;
          if (s[i] !== '"') break;
          field += '"';
          i++;
        }
        if (s[i] !== "," && s[i] !== "\n" && s.slice(i, i + 2) !== "\r\n") {
          throw new Fail(i, "expected comma or line break after closing quote");
        }
      } else {
        let j = i;
        while (!',\n\r"'.includes(s[j])) j++;
        if (s[j] === '"') throw new Fail(j, "quote in unquoted field");
        if (s[j] === "\r" && s[j + 1] !== "\n") throw new Fail(j, "bare CR");
        field = s.slice(i, j);
        i = j;
      }
      fields.push(field);
      if (s[i++] !== ",") {
        if (s[i - 1] === "\r") i++;
        break;
      }
    }
    if (width < 0) width = fields.length;
    else if (fields.length !== width) throw new Fail(start, `expected ${width} fields, found ${fields.length}`);
    out.push(fields.map((f) => encode(f, fields.length === 1)).join(",") + "\n");
  }
  return out.join("");
}

try {
  process.stdout.write(parse(), "latin1");
} catch (e) {
  if (!(e instanceof Fail)) throw e;
  process.stdout.write(e.message + "\n");
}
