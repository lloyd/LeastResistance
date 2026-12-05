"use strict";
const docweave = require("./docweave");

class NoMatch extends Error {}

function select(client, doc, sel) {
  if (sel === "root") return client.@@dw_root(«doc»);
  const eq = sel.indexOf("=");
  const key = eq < 0 ? sel : sel.slice(0, eq);
  const value = eq < 0 ? "" : sel.slice(eq + 1);
  const found = client.@@dw_find(«doc, key, value»);
  if (found.length === 0) throw new NoMatch();
  return found[0];
}

function addRows(client, doc, node, lines) {
  const b = client.@@dw_graft(«doc, node, -1»);
  try {
    for (const line of lines) {
      b.@@dw_open_row();
      for (const cell of line.split(" | ")) b.@@dw_cell(«cell»);
      b.@@dw_close_row();
    }
    for (let attempt = 0; ; attempt++) {
      try {
        b.@@dw_commit();
        return;
      } catch (e) {
        if (!(e instanceof docweave.LibError) || e.code !== "busy" || attempt === 2) throw e;
      }
    }
  } catch (e) {
    b.@@dw_abandon();
    throw e;
  }
}

function step(client, doc, line, block) {
  const f = line.split(" ");
  const node = select(client, doc, f[1]);
  const rest = f.slice(2).join(" ");
  if (f[0] === "add") client.@@dw_insert_para(«doc, node, -1, rest»);
  else if (f[0] === "rows") addRows(client, doc, node, block);
  else if (f[0] === "title") client.@@dw_set_text(«doc, node, rest»);
  else if (f[0] === "drop") client.@@dw_delete(«doc, node»);
  else {
    const eq = rest.indexOf("=");
    const key = eq < 0 ? rest : rest.slice(0, eq);
    const value = eq < 0 ? "" : rest.slice(eq + 1);
    client.@@dw_set_attr(«doc, node, key, value»);
  }
}

// Edits go to a copy, so a failed job only has to throw the copy away and
// the original keeps its id counter untouched.
function job(client, doc, steps) {
  const wip = doc + "_wip";
  try {
    client.@@dw_copy(«doc, wip»);
  } catch (e) {
    if (!(e instanceof docweave.LibError)) throw e;
    return `${doc}: ${e.code}`;
  }
  for (let k = 0; k < steps.length; k++) {
    try {
      step(client, wip, steps[k][0], steps[k][1]);
    } catch (e) {
      if (!(e instanceof docweave.LibError) && !(e instanceof NoMatch)) throw e;
      client.@@dw_drop(«wip»);
      return `${doc}: failed at step ${k + 1} (${e instanceof NoMatch ? "no match" : e.code})`;
    }
  }
  const size = client.@@dw_size(«wip»);
  client.@@dw_drop(«doc»);
  client.@@dw_rename(«wip, doc»);
  return `${doc}: ok, ${size} nodes`;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
if (lines[lines.length - 1] === "") lines.pop();
const client = docweave.connect();
const out = [];
let i = 0;
while (i < lines.length) {
  const doc = lines[i++].split(" ")[1];
  const steps = [];
  while (lines[i] !== "done") {
    const line = lines[i++];
    const block = [];
    if (line.startsWith("rows ")) {
      while (lines[i] !== "end") block.push(lines[i++]);
      i++;
    }
    steps.push([line, block]);
  }
  i++;
  out.push(job(client, doc, steps));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
