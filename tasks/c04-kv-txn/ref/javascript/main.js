"use strict";
const kvtape = require("./kvtape");

class Failed extends Error {
  constructor(code) {
    super(code);
    this.code = code;
  }
}

function runGroup(client, ops) {
  const marks = new Map();
  let written = 0;
  const mark = (...tapes) => {
    for (const t of tapes) if (!marks.has(t)) marks.set(t, client.@@mark(«t»));
  };
  const apply = (f) => {
    switch (f[0]) {
      case "set":
        mark(f[1]);
        client.@@put(«f[1], f[2], Number(f[3])»);
        written++;
        break;
      case "del":
        mark(f[1]);
        client.@@remove(«f[1], f[2]»);
        written++;
        break;
      case "add": {
        mark(f[1]);
        const value = client.@@get(«f[1], f[2]») + Number(f[3]);
        client.@@put(«f[1], f[2], value»);
        written++;
        break;
      }
      case "move": {
        const [, src, dst, key] = f;
        mark(src, dst);
        const value = client.@@get(«src, key»);
        client.@@put(«dst, key, value»);
        written++;
        client.@@remove(«src, key»);
        written++;
        break;
      }
      case "expect":
        if (client.@@get(«f[1], f[2]») !== Number(f[3])) throw new Failed("mismatch");
        break;
      case "abort":
        throw new Failed("aborted");
    }
  };
  for (let n = 0; n < ops.length; n++) {
    try {
      apply(ops[n]);
    } catch (e) {
      if (!(e instanceof Failed || e instanceof kvtape.LibError)) throw e;
      for (const [t, m] of marks) client.@@rewind(«t, m»);
      return `failed ${n + 1} ${e.code} undone ${written}`;
    }
  }
  return `ok ${written}`;
}

function top(client, [cmd, tape]) {
  try {
    if (cmd === "check") {
      const records = client.@@records(«tape»);
      return `${tape} records ${records} live ${client.@@size(«tape»)}`;
    }
    return `${tape} dropped ${client.@@compact(«tape»)}`;
  } catch (e) {
    if (e instanceof kvtape.NotFound) return `${tape} missing`;
    if (e instanceof kvtape.Invalid) return `${tape} invalid`;
    throw e;
  }
}

const client = kvtape.connect();
const out = [];
let label = null;
let ops = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter(Boolean);
  if (f.length === 0) continue;
  if (label !== null) {
    if (f[0] === "end") {
      out.push(`${label} ${runGroup(client, ops)}`);
      label = null;
    } else {
      ops.push(f);
    }
  } else if (f[0] === "begin") {
    label = f[1];
    ops = [];
  } else {
    out.push(top(client, f));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
