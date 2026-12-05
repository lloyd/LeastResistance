"use strict";
const cronicle = require("./cronicle");

const ATTEMPTS = 3;
const REASONS = [[cronicle.Invalid, "invalid"], [cronicle.NotFound, "missing"], [cronicle.Blocked, "blocked"],
  [cronicle.Conflict, "taken"], [cronicle.Refused, "refused"]];

function write(op, attempts) {
  for (let k = 0; ; k++) {
    try {
      return op();
    } catch (e) {
      if (!(e instanceof cronicle.Refused) || k === attempts - 1) throw e;
    }
  }
}

function step(client, f, done) {
  const start = client.@@cr_stamp(«client.@@cr_parse_date(«f[2]»), client.@@cr_parse_time(«f[3]»)»);
  if (f[0] === "book") {
    const [res, length, who] = [f[1], Number(f[4]), f[5]];
    const id = write(() => client.@@cr_book(«res, start, start + length, who»), ATTEMPTS);
    done.push([id, null]);
    return `#${id}`;
  }
  const id = Number(f[1]);
  const old = client.@@cr_booking(«id»).start;
  write(() => client.@@cr_move(«id, start»), ATTEMPTS);
  done.push([id, old]);
  return `~${id}`;
}

function undo(client, done) {
  for (const [id, old] of done.reverse()) {
    if (old === null) client.@@cr_cancel(«id»);
    else write(() => client.@@cr_move(«id, old»), Infinity);
  }
}

function batch(client, n, steps) {
  const done = [], words = [];
  for (let k = 0; k < steps.length; k++) {
    try {
      words.push(step(client, steps[k], done));
    } catch (e) {
      const hit = REASONS.find(([kind]) => e instanceof kind);
      if (!hit) throw e;
      undo(client, done);
      return `batch ${n} failed at step ${k + 1}: ${hit[1]}`;
    }
  }
  return `batch ${n} ok: ${words.join(" ")}`;
}

const client = cronicle.connect();
const out = [];
let steps = null;
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/).filter((w) => w);
  if (f.length === 1 && f[0] === "batch") {
    steps = [];
  } else if (f.length === 1 && f[0] === "end" && steps) {
    out.push(batch(client, out.length + 1, steps));
    steps = null;
  } else if (steps && f.length) {
    steps.push(f);
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
