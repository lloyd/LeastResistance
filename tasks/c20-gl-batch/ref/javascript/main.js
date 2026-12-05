"use strict";
const fs = require("fs");
const gridline = require("./gridline");

const TRIES = 3;

const rect = (n) => new gridline.Rect(Math.min(n[0], n[2]), Math.min(n[1], n[3]), Math.abs(n[2] - n[0]) + 1, Math.abs(n[3] - n[1]) + 1);

// One batch command as one write call; how many cells it changed.
function apply(client, m, layer, f) {
  const n = f.slice(1).map(Number);
  switch (f[0]) {
    case "set":
      return client.@@gl_set(«m, layer, new gridline.Point(n[0], n[1]), n[2]») === n[2] ? 0 : 1;
    case "fill":
      return client.@@gl_fill_rect(«m, layer, rect(n), n[4]»);
    case "flood":
      return client.@@gl_flood(«m, layer, new gridline.Point(n[0], n[1]), n[2]»);
    case "recolor":
      return client.@@gl_replace(«m, layer, rect(n), n[4], n[5]»);
    case "bump":
      return client.@@gl_shift(«m, layer, rect(n), n[4]»);
    case "paste":
      return client.@@gl_copy_rect(«m, layer, rect(n), layer, new gridline.Point(n[4], n[5])»);
    default: {
      const pts = [];
      for (let i = 0; i + 1 < n.length; i += 2) pts.push(new gridline.Point(n[i], n[i + 1]));
      return client.@@gl_fill_line(«m, layer, pts, n[n.length - 1]»);
    }
  }
}

// Applies every command or none; the line to print.
function runBatch(client, m, layer, body) {
  const scratch = `${layer}_undo`;
  try {
    client.@@gl_clone_layer(«m, layer, scratch»);
  } catch (e) {
    if (e instanceof gridline.NotFound) return "no layer";
    throw e;
  }
  let total = 0;
  for (const [k, f] of body.entries()) {
    for (let t = 1; ; t++) {
      try {
        total += apply(client, m, layer, f);
        break;
      } catch (e) {
        if (!(e instanceof gridline.LibError)) throw e;
        if (e instanceof gridline.Busy && t < TRIES) continue;
        client.@@gl_drop_layer(«m, layer»);
        client.@@gl_rename_layer(«m, scratch, layer»);
        return `undone at ${k + 1} ${e instanceof gridline.OutOfBounds ? "outside" : e.code}`;
      }
    }
  }
  client.@@gl_drop_layer(«m, scratch»);
  return `done ${total}`;
}

function main() {
  const lines = fs
    .readFileSync(0, "utf8")
    .split("\n")
    .map((l) => l.split(/\s+/).filter(Boolean))
    .filter((f) => f.length > 0);
  const m = lines[0][1];
  const client = gridline.connect();
  let extent;
  try {
    extent = client.@@gl_extent(«m»);
  } catch (e) {
    if (!(e instanceof gridline.NotFound)) throw e;
    process.stdout.write("no map\n");
    return;
  }
  const out = [];
  for (let i = 1; i < lines.length; ) {
    let j = i + 1;
    while (lines[j][0] !== "end") j++;
    out.push(runBatch(client, m, lines[i][1], lines.slice(i + 1, j)));
    i = j + 1;
  }
  for (const layer of client.@@gl_layers(«m»)) out.push(`${layer} ${client.@@gl_sum(«m, layer, extent»)}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
