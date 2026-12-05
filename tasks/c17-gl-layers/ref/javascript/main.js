"use strict";
const gridline = require("./gridline");

const WORDS = [
  [gridline.NotFound, "missing"],
  [gridline.Conflict, "exists"],
  [gridline.Full, "full"],
  [gridline.OutOfBounds, "outside"],
  [gridline.Locked, "locked"],
  [gridline.Invalid, "invalid"],
];

const rect = (x0, y0, x1, y1) => new gridline.Rect(Math.min(x0, x1), Math.min(y0, y1), Math.abs(x1 - x0) + 1, Math.abs(y1 - y0) + 1);

// A new layer target: the first source with the others stamped on it in
// order, or no new layer at all when a step fails.
function flatten(client, m, extent, target, sources) {
  client.@@gl_clone_layer(«m, sources[0], target»);
  let total = 0;
  try {
    for (const src of sources.slice(1)) total += client.@@gl_stamp(«m, src, extent, target, new gridline.Point(0, 0), 0»);
  } catch (e) {
    client.@@gl_drop_layer(«m, target»);
    throw e;
  }
  return total;
}

function command(client, m, extent, f) {
  const n = f.map(Number);
  switch (f[0]) {
    case "new":
      client.@@gl_add_layer(«m, f[1], n[2]»);
      return "ok";
    case "dup":
      client.@@gl_clone_layer(«m, f[1], f[2]»);
      return "ok";
    case "rename":
      client.@@gl_rename_layer(«m, f[1], f[2]»);
      return "ok";
    case "drop":
      client.@@gl_drop_layer(«m, f[1]»);
      return "ok";
    case "layers":
      return ["layers", ...client.@@gl_layers(«m»)].join(" ");
    case "stamp":
    case "copy": {
      const r = rect(n[2], n[3], n[4], n[5]);
      const at = new gridline.Point(n[7], n[8]);
      const count = f[0] === "stamp" ? client.@@gl_stamp(«m, f[1], r, f[6], at, 0») : client.@@gl_copy_rect(«m, f[1], r, f[6], at»);
      return `changed ${count}`;
    }
    case "lock":
      return `lock ${client.@@gl_lock(«m, rect(n[1], n[2], n[3], n[4])»)}`;
    case "unlock":
      client.@@gl_unlock(«m, n[1]»);
      return "ok";
    case "locks": {
      const held = client.@@gl_locks(«m»);
      const rows = held.map(([id, r]) => `${id} ${r.x} ${r.y} ${r.x + r.w - 1} ${r.y + r.h - 1}`);
      return [...rows, `locks ${held.length}`].join("\n");
    }
    case "flatten":
      return `changed ${flatten(client, m, extent, f[1], f.slice(2))}`;
  }
  return "";
}

function main() {
  const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
  const m = lines[0].trim().split(/\s+/)[1];
  const client = gridline.connect();
  let extent;
  try {
    extent = client.@@gl_extent(«m»);
  } catch (e) {
    if (e instanceof gridline.NotFound) return "no map\n";
    throw e;
  }
  const out = [];
  for (const line of lines.slice(1)) {
    try {
      out.push(command(client, m, extent, line.trim().split(/\s+/)));
    } catch (e) {
      const hit = WORDS.find(([kind]) => e instanceof kind);
      if (!hit) throw e;
      out.push(hit[1]);
    }
  }
  return out.map((x) => x + "\n").join("");
}

process.stdout.write(main());
