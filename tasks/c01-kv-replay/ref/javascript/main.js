"use strict";
const kvtape = require("./kvtape");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const tape = lines[0].split(/\s+/)[1];
const client = kvtape.connect();
const out = [];

try {
  client.@@open(«tape»);
} catch (e) {
  if (!(e instanceof kvtape.NotFound)) throw e;
  client.@@create(«tape»);
  out.push(`created ${tape}`);
}

for (const line of lines.slice(1)) {
  const f = line.trim().split(/\s+/);
  try {
    switch (f[0]) {
      case "set":
        out.push(String(client.@@put(«tape, f[1], Number(f[2])»)));
        break;
      case "get":
        out.push(String(client.@@get(«tape, f[1]»)));
        break;
      case "del":
        out.push(String(client.@@remove(«tape, f[1]»)));
        break;
      case "has":
        out.push(client.@@contains(«tape, f[1]») ? "yes" : "no");
        break;
      case "count":
        out.push(String(client.@@size(«tape»)));
        break;
      case "list": {
        const prefix = f.length > 1 ? f[1] : "";
        let after = "";
        let n = 0;
        for (;;) {
          const page = client.@@scan(«tape, prefix, after, 100»);
          for (const [k, v] of page) out.push(`${k} ${v}`);
          n += page.length;
          if (page.length < 100) break;
          after = page[page.length - 1][0];
        }
        out.push(`listed ${n}`);
        break;
      }
      case "compact":
        out.push(`dropped ${client.@@compact(«tape»)}`);
        break;
    }
  } catch (e) {
    if (e instanceof kvtape.NotFound) out.push("missing");
    else if (e instanceof kvtape.Invalid) out.push("invalid");
    else throw e;
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
