"use strict";
const fs = require("fs");
const gridline = require("./gridline");

const TRIES = 3;
const WORDS = [
  [gridline.Invalid, "invalid"],
  [gridline.NotFound, "missing"],
  [gridline.Conflict, "conflict"],
  [gridline.OutOfBounds, "outside"],
  [gridline.Busy, "busy"],
  [gridline.Locked, "locked"],
  [gridline.Unreachable, "unreachable"],
  [gridline.Full, "full"],
];

function word(e) {
  const hit = WORDS.find(([cls]) => e instanceof cls);
  if (!hit) throw e;
  return hit[1];
}

const rect = (x0, y0, x1, y1) => new gridline.Rect(Math.min(x0, x1), Math.min(y0, y1), Math.abs(x1 - x0) + 1, Math.abs(y1 - y0) + 1);

// Runs writes, trying each again at once while it is busy, and counts the calls.
class Writer {
  constructor() {
    this.calls = 0;
    this.busy = 0;
  }

  write(fn) {
    for (let n = 1; ; n++) {
      this.calls++;
      try {
        return fn();
      } catch (e) {
        if (!(e instanceof gridline.Busy)) throw e;
        this.busy++;
        if (n === TRIES) throw e;
      }
    }
  }
}

function move(client, write, m, layer, src, at) {
  const vals = client.@@gl_read_rect(«m, layer, src»);
  const moved = write(() => client.@@gl_copy_rect(«m, layer, src, layer, at»));
  const left = [];
  for (let y = src.y; y < src.y + src.h; y++) {
    for (let x = src.x; x < src.x + src.w; x++) {
      const inside = at.x <= x && x < at.x + src.w && at.y <= y && y < at.y + src.h;
      left.push(inside ? vals[(y - at.y) * src.w + x - at.x] : 0);
    }
  }
  try {
    return `moved ${moved} cleared ${write(() => client.@@gl_write_rect(«m, layer, src, left»))}`;
  } catch (e) {
    return `moved ${moved} then ${word(e)}`;
  }
}

function command(client, write, m, f) {
  const layer = f[1];
  const n = f.slice(2).filter((v) => /^-?\d+$/.test(v)).map(Number);
  switch (f[0]) {
    case "set":
      return `was ${write(() => client.@@gl_set(«m, layer, new gridline.Point(n[0], n[1]), n[2]»))}`;
    case "move":
      return move(client, write, m, layer, rect(n[0], n[1], n[2], n[3]), new gridline.Point(n[4], n[5]));
    case "fill":
      return `changed ${write(() => client.@@gl_fill_rect(«m, layer, rect(n[0], n[1], n[2], n[3]), n[4]»))}`;
    case "flood":
      return `changed ${write(() => client.@@gl_flood(«m, layer, new gridline.Point(n[0], n[1]), n[2]»))}`;
    case "recolor":
      return `changed ${write(() => client.@@gl_replace(«m, layer, rect(n[0], n[1], n[2], n[3]), n[4], n[5]»))}`;
    case "bump":
      return `changed ${write(() => client.@@gl_shift(«m, layer, rect(n[0], n[1], n[2], n[3]), n[4]»))}`;
    case "copy":
      return `changed ${write(() => client.@@gl_copy_rect(«m, layer, rect(n[0], n[1], n[2], n[3]), f[6], new gridline.Point(n[4], n[5])»))}`;
    default:
      return "";
  }
}

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  const m = lines[0].split(/\s+/)[1];
  const client = gridline.connect();
  const writer = new Writer();
  const write = (fn) => writer.write(fn);
  const out = [];
  for (const line of lines.slice(1)) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length === 0) continue;
    try {
      out.push(command(client, write, m, f));
    } catch (e) {
      out.push(word(e));
    }
  }
  out.push(`attempts ${writer.calls} busy ${writer.busy}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
