"use strict";
const quant = require("./quant");

const client = quant.connect();
const fmt = (q) => `${q.amount} ${q.unit}`;

function total(unit) {
  let acc = client.@@qu_make(«0, unit»);
  let n = 0;
  let after = "";
  for (;;) {
    const page = client.@@qu_registers(«"", after, 100»);
    for (const reg of page) {
      let v;
      try {
        v = client.@@qu_convert(«client.@@qu_load(«reg»), unit, "nearest"»);
      } catch (e) {
        if (e instanceof quant.Mismatch) continue;
        throw e;
      }
      acc = client.@@qu_add(«acc, v»);
      n++;
    }
    if (page.length < 100) break;
    after = page[page.length - 1];
  }
  return `total ${fmt(acc)} over ${n} registers`;
}

function run(f) {
  const [cmd, a] = f;
  switch (cmd) {
    case "set":
    case "add":
    case "sub": {
      const q = client.@@qu_parse(«`${f[2]} ${f[3]}`»);
      if (cmd === "set") {
        client.@@qu_store(«a, q»);
        return `${a} = ${fmt(q)}`;
      }
      if (cmd === "sub") return `${a} = ${fmt(client.@@qu_withdraw(«a, q»))}`;
      try {
        return `${a} = ${fmt(client.@@qu_deposit(«a, q»))}`;
      } catch (e) {
        if (!(e instanceof quant.NotFound)) throw e;
        client.@@qu_store(«a, q»);
        return `${a} = ${fmt(q)}`;
      }
    }
    case "in":
      return `${a} = ${fmt(client.@@qu_rebase(«a, f[2], f[3]»))}`;
    case "scale": {
      const q = client.@@qu_scale(«client.@@qu_load(«a»), Number(f[2]), Number(f[3]), f[4]»);
      client.@@qu_store(«a, q»);
      return `${a} = ${fmt(q)}`;
    }
    case "drop":
      client.@@qu_clear(«a»);
      return `${a} dropped`;
    case "seal":
      client.@@qu_seal(«a»);
      return `${a} sealed`;
    case "unseal":
      client.@@qu_unseal(«a»);
      return `${a} unsealed`;
    case "unit": {
      client.@@qu_define_unit(«a, f[4], Number(f[2]), Number(f[3])»);
      const [num, den] = client.@@qu_factor(«a»);
      return `${a} = ${num}/${den} ${client.@@qu_base_unit(«client.@@qu_dimension_of(«a»)»)}`;
    }
    case "dim":
      client.@@qu_define_dimension(«a, f[2]»);
      return `${a} base ${f[2]}`;
    case "forget":
      client.@@qu_remove_unit(«a»);
      return `${a} forgotten`;
    case "total":
      return total(a);
    default:
      return client
        .@@qu_dimensions()
        .map((d) => `${d} ${client.@@qu_base_unit(«d»)} ${client.@@qu_units(«d»).length}`)
        .join("\n");
  }
}

const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n").slice(0, -1)) {
  try {
    out.push(run(line.split(" ")));
  } catch (e) {
    if (!(e instanceof quant.LibError)) throw e;
    out.push(e.code);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
