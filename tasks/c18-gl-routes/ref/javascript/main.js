"use strict";
const fs = require("fs");
const gridline = require("./gridline");

const WORDS = [
  [gridline.OutOfBounds, "outside"],
  [gridline.Unreachable, "unreachable"],
  [gridline.Invalid, "invalid"],
];

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  const [, m, layer, wallText, trail] = lines[0].split(/\s+/);
  const wall = Number(wallText);
  const client = gridline.connect();
  const out = [];
  try {
    if (!client.@@gl_has_layer(«m, layer»)) {
      process.stdout.write("no layer\n");
      return;
    }
    if (!client.@@gl_has_layer(«m, trail»)) {
      client.@@gl_add_layer(«m, trail, 0»);
      out.push("new trail");
    }
  } catch (e) {
    if (!(e instanceof gridline.NotFound)) throw e;
    process.stdout.write("no map\n");
    return;
  }
  let extent = null;

  const command = (f) => {
    const n = f.slice(1).map(Number);
    if (f[0] === "trail") {
      extent ??= client.@@gl_extent(«m»);
      return `trail ${extent.w * extent.h - client.@@gl_count(«m, trail, extent, 0»)}`;
    }
    const a = new gridline.Point(n[0], n[1]);
    const b = new gridline.Point(n[2], n[3]);
    switch (f[0]) {
      case "dist": {
        const d = ["manhattan", "chebyshev", "euclid2"].map((k) => client.@@gl_distance(«a, b, k»));
        return `manhattan ${d[0]} chebyshev ${d[1]} euclid2 ${d[2]}`;
      }
      case "steps":
        return String(client.@@gl_steps(«m, layer, a, b, wall»));
      case "look":
        try {
          const p = client.@@gl_first_hit(«m, layer, a, b, wall»);
          return `hit ${p.x} ${p.y}`;
        } catch (e) {
          if (e instanceof gridline.NotFound) return "clear";
          throw e;
        }
      case "walk": {
        const route = client.@@gl_route(«m, layer, a, b, wall»);
        const head = `steps ${route.length - 1} cost ${client.@@gl_path_cost(«m, layer, route»)}`;
        try {
          return `${head} marked ${client.@@gl_fill_line(«m, trail, route, n[4]»)}`;
        } catch (e) {
          if (e instanceof gridline.Locked) return `${head} locked`;
          throw e;
        }
      }
      default:
        return "";
    }
  };

  for (const line of lines.slice(1)) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length === 0) continue;
    try {
      out.push(command(f));
    } catch (e) {
      const hit = WORDS.find(([cls]) => e instanceof cls);
      if (!hit) throw e;
      out.push(hit[1]);
    }
  }
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
