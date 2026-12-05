"use strict";
// gridline: named maps of integer layers. See gridline.md.
const fs = require("fs");

const FIXTURE = "gridline_fixture.txt";
const STATE = "gridline_state.txt";
const NAME = /^[a-z0-9_]{1,16}$/;
const VMAX = 999999999;
const CMAX = 1000000;
const DIM_MAX = 64;
const MAPS_MAX = 16;
const LAYERS_MAX = 16;
const LOCKS_MAX = 64;
const LINE_MAX = 4096;

class Point {
  constructor(x, y) {
    this.x = x;
    this.y = y;
  }
}

class Rect {
  constructor(x, y, w, h) {
    this.x = x;
    this.y = y;
    this.w = w;
    this.h = h;
  }
}

class LibError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
    this.name = this.constructor.name;
  }
}
class Invalid extends LibError { constructor(m) { super("invalid", m); } }
class NotFound extends LibError { constructor(m) { super("not_found", m); } }
class Conflict extends LibError { constructor(m) { super("conflict", m); } }
class OutOfBounds extends LibError { constructor(m) { super("out_of_bounds", m); } }
class Busy extends LibError { constructor(m) { super("busy", m); } }
class Locked extends LibError { constructor(m) { super("locked", m); } }
class Unreachable extends LibError { constructor(m) { super("unreachable", m); } }
class Full extends LibError { constructor(m) { super("full", m); } }

const isInt = (v) => Number.isSafeInteger(v);
const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

function checkName(s) {
  if (typeof s !== "string" || !NAME.test(s)) throw new Invalid(`bad name ${s}`);
}

function checkValue(v) {
  if (!isInt(v) || v < -VMAX || v > VMAX) throw new Invalid(`bad value ${v}`);
}

function toPoint(p) {
  if (p === null || typeof p !== "object" || !isInt(p.x) || !isInt(p.y)) throw new Invalid("bad point");
  return new Point(p.x, p.y);
}

function toRect(r) {
  if (r === null || typeof r !== "object" || ![r.x, r.y, r.w, r.h].every(isInt) || r.w < 1 || r.h < 1) {
    throw new Invalid("bad rect");
  }
  return new Rect(r.x, r.y, r.w, r.h);
}

function toLine(pts) {
  if (!Array.isArray(pts) || pts.length < 1 || pts.length > LINE_MAX) throw new Invalid("bad polyline");
  return pts.map(toPoint);
}

function checkCoord(p) {
  if (Math.abs(p.x) > CMAX || Math.abs(p.y) > CMAX) throw new Invalid("coordinate out of range");
}

function segment(a, b) {
  let x0 = a.x;
  let y0 = a.y;
  const dx = Math.abs(b.x - x0);
  const dy = -Math.abs(b.y - y0);
  const sx = x0 < b.x ? 1 : -1;
  const sy = y0 < b.y ? 1 : -1;
  let err = dx + dy;
  const out = [];
  for (;;) {
    out.push(new Point(x0, y0));
    if (x0 === b.x && y0 === b.y) return out;
    const e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

// The length is known from the points, so an overlong polyline is refused
// before anything is traced.
function cellsOf(pts) {
  let n = 1;
  for (let i = 1; i < pts.length; i++) n += Math.max(Math.abs(pts[i].x - pts[i - 1].x), Math.abs(pts[i].y - pts[i - 1].y));
  if (n > LINE_MAX) throw new Invalid("polyline has too many cells");
  const out = [pts[0]];
  for (let i = 1; i < pts.length; i++) out.push(...segment(pts[i - 1], pts[i]).slice(1));
  return out;
}

const NEIGHBOURS = [[0, -1], [1, 0], [0, 1], [-1, 0]];

function region(m, cells, seed) {
  const start = seed.y * m.w + seed.x;
  const want = cells[start];
  const seen = new Set([start]);
  const todo = [start];
  while (todo.length) {
    const i = todo.pop();
    const x = i % m.w;
    const y = Math.floor(i / m.w);
    for (const [ox, oy] of NEIGHBOURS) {
      const nx = x + ox;
      const ny = y + oy;
      const j = ny * m.w + nx;
      if (nx >= 0 && nx < m.w && ny >= 0 && ny < m.h && !seen.has(j) && cells[j] === want) {
        seen.add(j);
        todo.push(j);
      }
    }
  }
  return [...seen].sort((a, b) => a - b);
}

function cover(idx, m) {
  let x0 = Infinity;
  let y0 = Infinity;
  let x1 = -1;
  let y1 = -1;
  for (const i of idx) {
    const x = i % m.w;
    const y = Math.floor(i / m.w);
    x0 = Math.min(x0, x);
    y0 = Math.min(y0, y);
    x1 = Math.max(x1, x);
    y1 = Math.max(y1, y);
  }
  return new Rect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

function rectIdx(m, r) {
  const out = [];
  for (let y = r.y; y < r.y + r.h; y++) for (let x = r.x; x < r.x + r.w; x++) out.push(y * m.w + x);
  return out;
}

// Predecessors from a breadth-first search out of a, or null when b cannot be reached.
function bfs(m, cells, a, b, wall) {
  const ia = a.y * m.w + a.x;
  const ib = b.y * m.w + b.x;
  if (cells[ia] >= wall || cells[ib] >= wall) return null;
  const prev = new Map([[ia, -1]]);
  const queue = [ia];
  for (let head = 0; head < queue.length; head++) {
    const i = queue[head];
    if (i === ib) return prev;
    const x = i % m.w;
    const y = Math.floor(i / m.w);
    for (const [ox, oy] of NEIGHBOURS) {
      const nx = x + ox;
      const ny = y + oy;
      const j = ny * m.w + nx;
      if (nx >= 0 && nx < m.w && ny >= 0 && ny < m.h && !prev.has(j) && cells[j] < wall) {
        prev.set(j, i);
        queue.push(j);
      }
    }
  }
  return null;
}

function parse(text) {
  const maps = new Map();
  const busy = new Set();
  let m = null;
  let cells = null;
  for (const line of text.split("\n")) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length === 0) continue;
    const n = f.slice(2).map(Number);
    if (f[0] === "map") {
      m = { w: n[0], h: n[1], layers: new Map(), locks: new Map() };
      maps.set(f[1], m);
    } else if (f[0] === "lock") {
      m.locks.set(Number(f[1]), new Rect(n[0], n[1], n[2], n[3]));
    } else if (f[0] === "layer") {
      cells = [];
      m.layers.set(f[1], cells);
    } else if (f[0] === "row") {
      for (const v of f.slice(1)) cells.push(Number(v));
    } else if (f[0] === "busy") {
      busy.add(`${f[1]} ${f[2]} ${f[3]}`);
    }
  }
  return [maps, busy];
}

class Client {
  constructor(text, save) {
    [this._maps, this._busy] = parse(text);
    this._attempts = new Map();
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    let out = "";
    for (const name of [...this._maps.keys()].sort(cmp)) {
      const m = this._maps.get(name);
      out += `map ${name} ${m.w} ${m.h}\n`;
      for (const id of [...m.locks.keys()].sort((a, b) => a - b)) {
        const r = m.locks.get(id);
        out += `lock ${id} ${r.x} ${r.y} ${r.w} ${r.h}\n`;
      }
      for (const lname of [...m.layers.keys()].sort(cmp)) {
        const cells = m.layers.get(lname);
        out += `layer ${lname}\n`;
        for (let y = 0; y < m.h; y++) out += `row ${cells.slice(y * m.w, (y + 1) * m.w).join(" ")}\n`;
      }
    }
    return out;
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  _map(mapname) {
    if (!this._maps.has(mapname)) throw new NotFound(`no map ${mapname}`);
    return this._maps.get(mapname);
  }

  static _layer(m, layer) {
    if (!m.layers.has(layer)) throw new NotFound(`no layer ${layer}`);
    return m.layers.get(layer);
  }

  _open(mapname, layer) {
    const m = this._map(mapname);
    return [m, Client._layer(m, layer)];
  }

  static _inside(m, p) {
    if (p.x < 0 || p.x >= m.w || p.y < 0 || p.y >= m.h) throw new OutOfBounds("point outside the map");
  }

  static _insideRect(m, r) {
    if (r.x < 0 || r.y < 0 || r.w > m.w || r.h > m.h || r.x > m.w - r.w || r.y > m.h - r.h) {
      throw new OutOfBounds("rect outside the map");
    }
  }

  // The shared tail of every write: the attempt, busy, locks, then the cells.
  _write(mapname, layer, m, cells, idx, vals) {
    const key = `${mapname} ${layer}`;
    const n = (this._attempts.get(key) || 0) + 1;
    this._attempts.set(key, n);
    if (this._busy.has(`${key} ${n}`)) throw new Busy(`layer ${layer} is busy`);
    for (const i of idx) {
      const x = i % m.w;
      const y = Math.floor(i / m.w);
      for (const r of m.locks.values()) {
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) throw new Locked(`cell ${x} ${y} is locked`);
      }
    }
    const changed = new Set();
    idx.forEach((i, k) => {
      if (cells[i] !== vals[k]) changed.add(i);
      cells[i] = vals[k];
    });
    return changed.size;
  }

  _rectCall(mapname, layer, rect) {
    checkName(mapname);
    checkName(layer);
    const r = toRect(rect);
    const [m, cells] = this._open(mapname, layer);
    Client._insideRect(m, r);
    return [m, cells, r];
  }

  _lineCall(mapname, layer, line) {
    checkName(mapname);
    checkName(layer);
    const pts = toLine(line);
    const [m, cells] = this._open(mapname, layer);
    for (const p of pts) Client._inside(m, p);
    return [m, cells, cellsOf(pts)];
  }

  _seedCall(mapname, layer, seed) {
    checkName(mapname);
    checkName(layer);
    const p = toPoint(seed);
    const [m, cells] = this._open(mapname, layer);
    Client._inside(m, p);
    return [m, cells, p];
  }

  _pathCall(mapname, layer, origin, target, wall) {
    checkName(mapname);
    checkName(layer);
    const a = toPoint(origin);
    const b = toPoint(target);
    checkValue(wall);
    const [m, cells] = this._open(mapname, layer);
    Client._inside(m, a);
    Client._inside(m, b);
    const prev = bfs(m, cells, a, b, wall);
    if (prev === null) throw new Unreachable("no path");
    const path = [];
    for (let i = b.y * m.w + b.x; i !== -1; i = prev.get(i)) path.push(new Point(i % m.w, Math.floor(i / m.w)));
    return path.reverse();
  }

  _copy(mapname, src, rect, dst, at, clear) {
    checkName(mapname);
    checkName(src);
    checkName(dst);
    const r = toRect(rect);
    const p = toPoint(at);
    if (clear !== null) checkValue(clear);
    const m = this._map(mapname);
    const scells = Client._layer(m, src);
    const dcells = Client._layer(m, dst);
    Client._insideRect(m, r);
    Client._insideRect(m, new Rect(p.x, p.y, r.w, r.h));
    const idx = [];
    const vals = [];
    for (let dy = 0; dy < r.h; dy++) {
      for (let dx = 0; dx < r.w; dx++) {
        const v = scells[(r.y + dy) * m.w + r.x + dx];
        if (v !== clear) {
          idx.push((p.y + dy) * m.w + p.x + dx);
          vals.push(v);
        }
      }
    }
    return this._write(mapname, dst, m, dcells, idx, vals);
  }

  @@gl_create_map(«mapname, width, height») {
    return this._run(() => {
      checkName(mapname);
      for (const d of [width, height]) if (!isInt(d) || d < 1 || d > DIM_MAX) throw new Invalid(`bad size ${d}`);
      if (this._maps.has(mapname)) throw new Conflict(`map ${mapname} exists`);
      if (this._maps.size >= MAPS_MAX) throw new Full("too many maps");
      this._maps.set(mapname, { w: width, h: height, layers: new Map(), locks: new Map() });
    });
  }

  @@gl_drop_map(«mapname») {
    return this._run(() => {
      checkName(mapname);
      this._map(mapname);
      this._maps.delete(mapname);
    });
  }

  @@gl_maps() {
    return this._run(() => [...this._maps.keys()].sort(cmp));
  }

  @@gl_extent(«mapname») {
    return this._run(() => {
      checkName(mapname);
      const m = this._map(mapname);
      return new Rect(0, 0, m.w, m.h);
    });
  }

  @@gl_add_layer(«mapname, layer, fill») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      checkValue(fill);
      const m = this._map(mapname);
      if (m.layers.has(layer)) throw new Conflict(`layer ${layer} exists`);
      if (m.layers.size >= LAYERS_MAX) throw new Full("too many layers");
      m.layers.set(layer, new Array(m.w * m.h).fill(fill));
    });
  }

  @@gl_drop_layer(«mapname, layer») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      const [m] = this._open(mapname, layer);
      m.layers.delete(layer);
    });
  }

  @@gl_layers(«mapname») {
    return this._run(() => {
      checkName(mapname);
      return [...this._map(mapname).layers.keys()].sort(cmp);
    });
  }

  @@gl_has_layer(«mapname, layer») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      return this._map(mapname).layers.has(layer);
    });
  }

  @@gl_rename_layer(«mapname, layer, newname») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      checkName(newname);
      const [m, cells] = this._open(mapname, layer);
      if (m.layers.has(newname)) throw new Conflict(`layer ${newname} exists`);
      m.layers.delete(layer);
      m.layers.set(newname, cells);
    });
  }

  @@gl_clone_layer(«mapname, layer, newname») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      checkName(newname);
      const [m, cells] = this._open(mapname, layer);
      if (m.layers.has(newname)) throw new Conflict(`layer ${newname} exists`);
      if (m.layers.size >= LAYERS_MAX) throw new Full("too many layers");
      m.layers.set(newname, cells.slice());
    });
  }

  @@gl_get(«mapname, layer, at») {
    return this._run(() => {
      const [m, cells, p] = this._seedCall(mapname, layer, at);
      return cells[p.y * m.w + p.x];
    });
  }

  @@gl_read_row(«mapname, layer, y») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      if (!isInt(y)) throw new Invalid(`bad row ${y}`);
      const [m, cells] = this._open(mapname, layer);
      if (y < 0 || y >= m.h) throw new OutOfBounds(`row ${y} outside the map`);
      return cells.slice(y * m.w, (y + 1) * m.w);
    });
  }

  @@gl_read_rect(«mapname, layer, rect») {
    return this._run(() => {
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      return rectIdx(m, r).map((i) => cells[i]);
    });
  }

  @@gl_read_line(«mapname, layer, line») {
    return this._run(() => {
      const [m, cells, trace] = this._lineCall(mapname, layer, line);
      return trace.map((p) => cells[p.y * m.w + p.x]);
    });
  }

  @@gl_sum(«mapname, layer, rect») {
    return this._run(() => {
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      return rectIdx(m, r).reduce((s, i) => s + cells[i], 0);
    });
  }

  @@gl_extrema(«mapname, layer, rect») {
    return this._run(() => {
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      const vals = rectIdx(m, r).map((i) => cells[i]);
      return [Math.min(...vals), Math.max(...vals)];
    });
  }

  @@gl_count(«mapname, layer, rect, value») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      return rectIdx(m, r).filter((i) => cells[i] === value).length;
    });
  }

  @@gl_find(«mapname, layer, value, start») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, p] = this._seedCall(mapname, layer, start);
      for (let i = p.y * m.w + p.x; i < m.w * m.h; i++) {
        if (cells[i] === value) return new Point(i % m.w, Math.floor(i / m.w));
      }
      throw new NotFound(`no cell holds ${value}`);
    });
  }

  @@gl_region_size(«mapname, layer, seed») {
    return this._run(() => {
      const [m, cells, p] = this._seedCall(mapname, layer, seed);
      return region(m, cells, p).length;
    });
  }

  @@gl_region_bounds(«mapname, layer, seed») {
    return this._run(() => {
      const [m, cells, p] = this._seedCall(mapname, layer, seed);
      return cover(region(m, cells, p), m);
    });
  }

  @@gl_bounds(«mapname, layer, value») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      checkValue(value);
      const [m, cells] = this._open(mapname, layer);
      const idx = [];
      cells.forEach((v, i) => {
        if (v === value) idx.push(i);
      });
      if (idx.length === 0) throw new NotFound(`no cell holds ${value}`);
      return cover(idx, m);
    });
  }

  @@gl_trace(«origin, target») {
    return this._run(() => {
      const a = toPoint(origin);
      const b = toPoint(target);
      checkCoord(a);
      checkCoord(b);
      if (Math.max(Math.abs(b.x - a.x), Math.abs(b.y - a.y)) + 1 > LINE_MAX) throw new Invalid("line has too many cells");
      return segment(a, b);
    });
  }

  @@gl_distance(«a, b, metric») {
    return this._run(() => {
      const p = toPoint(a);
      const q = toPoint(b);
      checkCoord(p);
      checkCoord(q);
      const dx = Math.abs(q.x - p.x);
      const dy = Math.abs(q.y - p.y);
      if (metric === "manhattan") return dx + dy;
      if (metric === "chebyshev") return Math.max(dx, dy);
      if (metric === "euclid2") return dx * dx + dy * dy;
      throw new Invalid(`bad metric ${metric}`);
    });
  }

  @@gl_first_hit(«mapname, layer, origin, target, opaque») {
    return this._run(() => {
      checkName(mapname);
      checkName(layer);
      const a = toPoint(origin);
      const b = toPoint(target);
      checkValue(opaque);
      const [m, cells] = this._open(mapname, layer);
      Client._inside(m, a);
      Client._inside(m, b);
      for (const p of segment(a, b).slice(1)) if (cells[p.y * m.w + p.x] >= opaque) return p;
      throw new NotFound("nothing in the way");
    });
  }

  @@gl_path_cost(«mapname, layer, line») {
    return this._run(() => {
      const [m, cells, trace] = this._lineCall(mapname, layer, line);
      return trace.slice(1).reduce((s, p) => s + cells[p.y * m.w + p.x], 0);
    });
  }

  @@gl_steps(«mapname, layer, origin, target, wall») {
    return this._run(() => this._pathCall(mapname, layer, origin, target, wall).length - 1);
  }

  @@gl_route(«mapname, layer, origin, target, wall») {
    return this._run(() => this._pathCall(mapname, layer, origin, target, wall));
  }

  @@gl_set(«mapname, layer, at, value») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, p] = this._seedCall(mapname, layer, at);
      const i = p.y * m.w + p.x;
      const old = cells[i];
      this._write(mapname, layer, m, cells, [i], [value]);
      return old;
    });
  }

  @@gl_fill_rect(«mapname, layer, rect, value») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      const idx = rectIdx(m, r);
      return this._write(mapname, layer, m, cells, idx, idx.map(() => value));
    });
  }

  @@gl_fill_line(«mapname, layer, line, value») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, trace] = this._lineCall(mapname, layer, line);
      const idx = trace.map((p) => p.y * m.w + p.x);
      return this._write(mapname, layer, m, cells, idx, idx.map(() => value));
    });
  }

  @@gl_flood(«mapname, layer, seed, value») {
    return this._run(() => {
      checkValue(value);
      const [m, cells, p] = this._seedCall(mapname, layer, seed);
      const idx = region(m, cells, p);
      return this._write(mapname, layer, m, cells, idx, idx.map(() => value));
    });
  }

  @@gl_replace(«mapname, layer, rect, was, now») {
    return this._run(() => {
      checkValue(was);
      checkValue(now);
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      const idx = rectIdx(m, r).filter((i) => cells[i] === was);
      return this._write(mapname, layer, m, cells, idx, idx.map(() => now));
    });
  }

  @@gl_shift(«mapname, layer, rect, delta») {
    return this._run(() => {
      checkValue(delta);
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      const idx = rectIdx(m, r);
      const vals = idx.map((i) => cells[i] + delta);
      if (vals.some((v) => v < -VMAX || v > VMAX)) throw new Invalid("a shifted value is out of range");
      return this._write(mapname, layer, m, cells, idx, vals);
    });
  }

  @@gl_write_rect(«mapname, layer, rect, values») {
    return this._run(() => {
      const [m, cells, r] = this._rectCall(mapname, layer, rect);
      if (!Array.isArray(values) || values.length !== r.w * r.h) throw new Invalid("wrong number of values");
      values.forEach(checkValue);
      return this._write(mapname, layer, m, cells, rectIdx(m, r), values.slice());
    });
  }

  @@gl_copy_rect(«mapname, src, rect, dst, at») {
    return this._run(() => this._copy(mapname, src, rect, dst, at, null));
  }

  @@gl_stamp(«mapname, src, rect, dst, at, clear») {
    return this._run(() => {
      checkValue(clear);
      return this._copy(mapname, src, rect, dst, at, clear);
    });
  }

  @@gl_lock(«mapname, rect») {
    return this._run(() => {
      checkName(mapname);
      const r = toRect(rect);
      const m = this._map(mapname);
      Client._insideRect(m, r);
      if (m.locks.size >= LOCKS_MAX) throw new Full("too many locks");
      const n = Math.max(0, ...m.locks.keys()) + 1;
      m.locks.set(n, r);
      return n;
    });
  }

  @@gl_unlock(«mapname, id») {
    return this._run(() => {
      checkName(mapname);
      if (!isInt(id)) throw new Invalid(`bad lock ${id}`);
      const m = this._map(mapname);
      if (!m.locks.has(id)) throw new NotFound(`no lock ${id}`);
      m.locks.delete(id);
    });
  }

  @@gl_locks(«mapname») {
    return this._run(() => {
      checkName(mapname);
      const m = this._map(mapname);
      return [...m.locks.keys()].sort((a, b) => a - b).map((id) => [id, m.locks.get(id)]);
    });
  }

  @@gl_is_locked(«mapname, at») {
    return this._run(() => {
      checkName(mapname);
      const p = toPoint(at);
      const m = this._map(mapname);
      Client._inside(m, p);
      return [...m.locks.values()].some((r) => p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h);
    });
  }
}

// Loads the store. Not counted as a call.
function connect() {
  let text = "";
  try {
    text = fs.readFileSync(FIXTURE, "utf8");
  } catch {
    text = "";
  }
  return new Client(text, STATE);
}

module.exports = { connect, Point, Rect, LibError, Invalid, NotFound, Conflict, OutOfBounds, Busy, Locked, Unreachable, Full };
