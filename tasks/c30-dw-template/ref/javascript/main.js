"use strict";
const docweave = require("./docweave");

function add(client, doc, slot, lines, rows) {
  const found = client.@@dw_find(«doc, "slot", slot»);
  if (found.length === 0) return `${slot}: no match`;
  const b = client.@@dw_graft(«doc, found[0], -1»);
  let last, made;
  try {
    for (const line of lines) {
      if (rows) {
        b.@@dw_open_row();
        for (const cell of line.split(" | ")) b.@@dw_cell(«cell»);
        b.@@dw_close_row();
      } else {
        b.@@dw_item(«line»);
      }
    }
    last = b.@@dw_last_id();
    made = b.@@dw_commit();
  } catch (e) {
    b.@@dw_abandon();
    throw e;
  }
  return `${slot}: added ${made}, last ${last}`;
}

function fill(client, doc, slot, text) {
  const found = client.@@dw_find(«doc, "slot", slot»);
  if (found.length === 0) return `${slot}: no match`;
  for (const node of found) client.@@dw_set_text(«doc, node, text»);
  return `${slot}: filled ${found.length}`;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
if (lines[lines.length - 1] === "") lines.pop();
const client = docweave.connect();
const out = [];
let doc = null;
let live = false;
let i = 0;
while (i < lines.length) {
  const line = lines[i++];
  const f = line.split(" ");
  const block = [];
  if (f[0] === "rows" || f[0] === "items") {
    while (lines[i] !== "end") block.push(lines[i++]);
    i++;
  }
  if (f[0] === "use") {
    doc = f[3];
    live = true;
    try {
      client.@@dw_copy(«f[1], doc»);
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      out.push(`${doc}: ${e.code}`);
      live = false;
    }
    continue;
  }
  if (!live) continue;
  if (f[0] === "done") {
    out.push(`${doc}: ${client.@@dw_size(«doc»)} nodes`);
    const root = client.@@dw_root(«doc»);
    const text = client.@@dw_render(«doc, root»);
    if (text) out.push(...text.slice(0, -1).split("\n"));
    live = false;
    continue;
  }
  const slot = f[1];
  try {
    if (f[0] === "fill") out.push(fill(client, doc, slot, f.slice(2).join(" ")));
    else out.push(add(client, doc, slot, block, f[0] === "rows"));
  } catch (e) {
    if (!(e instanceof docweave.LibError)) throw e;
    out.push(`${slot}: ${e.code}`);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
