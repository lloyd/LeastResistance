"use strict";
const docweave = require("./docweave");

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l !== "");
const doc = lines[0].split(" ")[1];
const client = docweave.connect();
const out = [];

function select(sel) {
  if (sel === "root") return client.@@dw_root(«doc»);
  const eq = sel.indexOf("=");
  const key = eq < 0 ? sel : sel.slice(0, eq);
  const value = eq < 0 ? "" : sel.slice(eq + 1);
  const found = client.@@dw_find(«doc, key, value»);
  return found.length ? found[0] : null;
}

function run(line) {
  const f = line.split(" ");
  const node = select(f[1]);
  if (node === null) return ["no match"];
  const rest = f.slice(2).join(" ");
  switch (f[0]) {
    case "show": {
      const text = client.@@dw_render(«doc, node»);
      return text ? text.slice(0, -1).split("\n") : ["(empty)"];
    }
    case "path": {
      const kinds = [];
      for (let cur = node; cur; cur = client.@@dw_parent(«doc, cur»)) kinds.unshift(client.@@dw_kind(«doc, cur»));
      return [kinds.join("/")];
    }
    case "attrs": {
      const pairs = client.@@dw_attrs(«doc, node»);
      return [pairs.length ? pairs.map(([k, v]) => `${k}=${v}`).join(" ") : "(none)"];
    }
    case "set": {
      const eq = f[2].indexOf("=");
      const key = eq < 0 ? f[2] : f[2].slice(0, eq);
      const value = eq < 0 ? "" : f[2].slice(eq + 1);
      client.@@dw_set_attr(«doc, node, key, value»);
      return ["ok"];
    }
    case "unset":
      client.@@dw_del_attr(«doc, node, f[2]»);
      return ["ok"];
    case "text":
      client.@@dw_set_text(«doc, node, rest»);
      return ["ok"];
    case "add":
      return [String(client.@@dw_insert_para(«doc, node, -1, rest»))];
    case "drop":
      return [`dropped ${client.@@dw_delete(«doc, node»)}`];
    case "move": {
      const target = select(f[2]);
      if (target === null) return ["no match"];
      client.@@dw_move(«doc, node, target, Number(f[3])»);
      return ["ok"];
    }
    default: {
      const style = f[2];
      let n = 0;
      for (const kid of client.@@dw_children(«doc, node»)) {
        if (client.@@dw_kind(«doc, kid») === "span" && client.@@dw_style_of(«doc, kid») !== style) {
          client.@@dw_restyle(«doc, kid, style»);
          n++;
        }
      }
      return [`restyled ${n}`];
    }
  }
}

for (const line of lines.slice(1)) {
  try {
    out.push(...run(line));
  } catch (e) {
    if (!(e instanceof docweave.LibError)) throw e;
    out.push(e.code);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
