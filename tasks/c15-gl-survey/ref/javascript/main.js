"use strict";
const gridline = require("./gridline");

const rect = (x0, y0, x1, y1) => new gridline.Rect(Math.min(x0, x1), Math.min(y0, y1), Math.abs(x1 - x0) + 1, Math.abs(y1 - y0) + 1);
const corners = (r) => `${r.x} ${r.y} ${r.x + r.w - 1} ${r.y + r.h - 1}`;

// The line to print for a query, or null when it prints nothing.
function query(client, m, layer, f) {
  const n = f.slice(1).map(Number);
  switch (f[0]) {
    case "at":
      return String(client.@@gl_get(«m, layer, new gridline.Point(n[0], n[1])»));
    case "box": {
      const r = rect(n[0], n[1], n[2], n[3]);
      const sum = client.@@gl_sum(«m, layer, r»);
      const [lo, hi] = client.@@gl_extrema(«m, layer, r»);
      return `sum ${sum} min ${lo} max ${hi}`;
    }
    case "where":
      try {
        return corners(client.@@gl_bounds(«m, layer, n[0]»));
      } catch (e) {
        if (e instanceof gridline.NotFound) return "none";
        throw e;
      }
    case "region": {
      const p = new gridline.Point(n[0], n[1]);
      const size = client.@@gl_region_size(«m, layer, p»);
      return `${size} in ${corners(client.@@gl_region_bounds(«m, layer, p»))}`;
    }
    case "sight":
      try {
        const hit = client.@@gl_first_hit(«m, layer, new gridline.Point(n[0], n[1]), new gridline.Point(n[2], n[3]), n[4]»);
        return `blocked at ${hit.x} ${hit.y}`;
      } catch (e) {
        if (e instanceof gridline.NotFound) return "clear";
        throw e;
      }
    case "cost": {
      const pts = [];
      for (let i = 0; i + 1 < n.length; i += 2) pts.push(new gridline.Point(n[i], n[i + 1]));
      return String(client.@@gl_path_cost(«m, layer, pts»));
    }
  }
  return null;
}

function main() {
  const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
  const [, m, layer] = lines[0].trim().split(/\s+/);
  const client = gridline.connect();
  try {
    if (!client.@@gl_has_layer(«m, layer»)) return "no layer\n";
  } catch (e) {
    if (e instanceof gridline.NotFound) return "no map\n";
    throw e;
  }
  const out = [];
  for (const line of lines.slice(1)) {
    try {
      const text = query(client, m, layer, line.trim().split(/\s+/));
      if (text !== null) out.push(text);
    } catch (e) {
      if (!(e instanceof gridline.OutOfBounds)) throw e;
      out.push("outside");
    }
  }
  return out.map((x) => x + "\n").join("");
}

process.stdout.write(main());
