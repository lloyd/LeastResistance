"use strict";
const gridline = require("./gridline");

function points(n) {
  const pts = [];
  for (let i = 0; i + 1 < n.length; i += 2) pts.push(new gridline.Point(n[i], n[i + 1]));
  return pts;
}

function main() {
  const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
  const [, m, layer, w, h] = lines[0].trim().split(/\s+/);
  const client = gridline.connect();
  const out = [];
  let has;
  try {
    has = client.@@gl_has_layer(«m, layer»);
  } catch (e) {
    if (!(e instanceof gridline.NotFound)) throw e;
    client.@@gl_create_map(«m, Number(w), Number(h)»);
    out.push("new map");
    has = false;
  }
  if (!has) {
    client.@@gl_add_layer(«m, layer, 0»);
    out.push("new layer");
  }

  let extent = null;
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    const n = f.slice(1).map(Number);
    try {
      switch (f[0]) {
        case "dot":
          out.push(`was ${client.@@gl_set(«m, layer, new gridline.Point(n[0], n[1]), n[2]»)}`);
          break;
        case "rect": {
          const r = new gridline.Rect(Math.min(n[0], n[2]), Math.min(n[1], n[3]), Math.abs(n[2] - n[0]) + 1, Math.abs(n[3] - n[1]) + 1);
          out.push(`changed ${client.@@gl_fill_rect(«m, layer, r, n[4]»)}`);
          break;
        }
        case "frame": {
          const pts = points([n[0], n[1], n[2], n[1], n[2], n[3], n[0], n[3], n[0], n[1]]);
          out.push(`changed ${client.@@gl_fill_line(«m, layer, pts, n[4]»)}`);
          break;
        }
        case "line":
          out.push(`changed ${client.@@gl_fill_line(«m, layer, points(n.slice(0, -1)), n[n.length - 1]»)}`);
          break;
        case "flood":
          out.push(`changed ${client.@@gl_flood(«m, layer, new gridline.Point(n[0], n[1]), n[2]»)}`);
          break;
        case "swap":
        case "show": {
          extent = extent || client.@@gl_extent(«m»);
          const cells = client.@@gl_read_rect(«m, layer, extent»);
          if (f[0] === "show") {
            for (let y = 0; y < extent.h; y++) out.push(cells.slice(y * extent.w, (y + 1) * extent.w).join(" "));
          } else {
            const swapped = cells.map((v) => (v === n[0] ? n[1] : v === n[1] ? n[0] : v));
            out.push(`changed ${client.@@gl_write_rect(«m, layer, extent, swapped»)}`);
          }
          break;
        }
      }
    } catch (e) {
      if (e instanceof gridline.OutOfBounds) out.push("outside");
      else if (e instanceof gridline.Locked) out.push("locked");
      else if (e instanceof gridline.Invalid) out.push("invalid");
      else throw e;
    }
  }
  return out.map((x) => x + "\n").join("");
}

process.stdout.write(main());
