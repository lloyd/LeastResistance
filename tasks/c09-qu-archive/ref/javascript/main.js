"use strict";
const quant = require("./quant");

const ATTEMPTS = 3;
const client = quant.connect();

function archive(series, unit, reg) {
  const q = client.@@qu_load(«reg»);
  const v = client.@@qu_convert(«q, unit, "nearest"»);
  const index = client.@@qu_record(«series, v»);
  for (let attempt = 1; ; attempt++) {
    try {
      client.@@qu_clear(«reg»);
      return `${reg}: archived as ${series}[${index}] = ${v.amount} ${v.unit}`;
    } catch (e) {
      if (e instanceof quant.Busy && attempt < ATTEMPTS) continue;
      if (e instanceof quant.LibError) client.@@qu_truncate(«series, index»);
      throw e;
    }
  }
}

function matching(prefix) {
  const names = [];
  let after = "";
  for (;;) {
    const page = client.@@qu_registers(«prefix, after, 100»);
    names.push(...page);
    if (page.length < 100) return names;
    after = page[page.length - 1];
  }
}

function main() {
  const lines = require("fs").readFileSync(0, "utf8").split("\n").slice(0, -1);
  const [, series, unit] = lines[0].split(" ");
  try {
    client.@@qu_dimension_of(«unit»);
  } catch (e) {
    if (!(e instanceof quant.LibError)) throw e;
    return `${unit}: ${e.code}\n`;
  }
  const out = [];
  for (const line of lines.slice(1)) {
    let names = [line];
    if (line.endsWith("*")) {
      names = matching(line.slice(0, -1));
      if (names.length === 0) out.push(`${line}: none`);
    }
    for (const reg of names) {
      try {
        out.push(archive(series, unit, reg));
      } catch (e) {
        if (!(e instanceof quant.LibError)) throw e;
        out.push(`${reg}: ${e.code}`);
      }
    }
  }
  let n = 0;
  try {
    n = client.@@qu_series_length(«series»);
  } catch (e) {
    if (!(e instanceof quant.NotFound)) throw e;
  }
  out.push(`${series}: ${n} readings`);
  return out.map((x) => x + "\n").join("");
}

process.stdout.write(main());
