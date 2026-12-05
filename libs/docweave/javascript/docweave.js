"use strict";
// docweave: named documents built as trees of nodes. See docweave.md.
const fs = require("fs");

const FIXTURE = "docweave_fixture.txt";
const STATE = "docweave_state.txt";
const NAME = /^[a-z0-9_]{1,16}$/;
const TEXT = /^[ -~]{1,64}$/;
const KEY = /^[a-z0-9_-]{1,16}$/;
const VALUE = /^[a-z0-9_.:-]{1,32}$/;
const STYLES = ["plain", "bold", "italic", "code"];
const MAX_ATTRS = 8;
const BLOCKS = ["section", "para", "list", "table"];
const HOLDS = {
  root: BLOCKS,
  section: BLOCKS,
  list: ["item"],
  table: ["row"],
  row: ["cell"],
  para: ["span"],
  item: ["span"],
  cell: ["span"],
  span: [],
};
const WRAP = { plain: "", bold: "*", italic: "_", code: "`" };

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
class Nesting extends LibError { constructor(m) { super("nesting", m); } }
class Broken extends LibError { constructor(m) { super("broken", m); } }
class Busy extends LibError { constructor(m) { super("busy", m); } }

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

function newNode(id, parent, kind) {
  return { id, parent, kind, text: "", style: "plain", ordered: false, columns: 0, attrs: new Map(), kids: [] };
}

function copyNode(n) {
  return { ...n, attrs: new Map(n.attrs), kids: [...n.kids] };
}

class Doc {
  constructor(next) {
    this.nodes = new Map();
    this.root = 0;
    this.next = next;
  }

  copy() {
    const d = new Doc(this.next);
    d.root = this.root;
    for (const [i, n] of this.nodes) d.nodes.set(i, copyNode(n));
    return d;
  }

  add(parent, kind, at = -1) {
    const n = newNode(this.next++, parent, kind);
    this.nodes.set(n.id, n);
    if (parent) {
      const kids = this.nodes.get(parent).kids;
      if (at < 0) kids.push(n.id);
      else kids.splice(at, 0, n.id);
    } else {
      this.root = n.id;
    }
    return n;
  }

  // [node, depth] pairs in document order.
  order(start) {
    const out = [];
    const stack = [[start || this.root, 0]];
    while (stack.length) {
      const [i, d] = stack.pop();
      const n = this.nodes.get(i);
      out.push([n, d]);
      for (let k = n.kids.length - 1; k >= 0; k--) stack.push([n.kids[k], d + 1]);
    }
    return out;
  }

  columnsOfRow(row) {
    return this.nodes.get(row.parent).columns;
  }
}

function line(n) {
  const head = `node ${n.id} ${n.parent} ${n.kind}`;
  switch (n.kind) {
    case "section": return `${head} ${n.text}`;
    case "span": return `${head} ${n.style} ${n.text}`;
    case "list": return `${head} ${n.ordered ? "ordered" : "bullet"}`;
    case "table": return `${head} ${n.columns}`;
    default: return head;
  }
}

// Splits off the first `count` space-separated fields, keeping the rest whole.
function fields(s, count) {
  const out = [];
  let rest = s;
  for (let i = 0; i < count; i++) {
    const j = rest.indexOf(" ");
    if (j < 0) {
      out.push(rest);
      return out;
    }
    out.push(rest.slice(0, j));
    rest = rest.slice(j + 1);
  }
  out.push(rest);
  return out;
}

function parse(text) {
  const docs = new Map();
  const snags = new Set();
  const stalls = new Set();
  let cur = null;
  for (const ln of text.split("\n")) {
    const f = ln.split(" ");
    if (f[0] === "doc" && f.length >= 3) {
      cur = new Doc(Number(f[2]));
      docs.set(f[1], cur);
    } else if (f[0] === "node" && cur && f.length >= 4) {
      const p = fields(ln, 4);
      const n = newNode(Number(p[1]), Number(p[2]), p[3]);
      const rest = p.length > 4 ? p[4] : "";
      if (n.kind === "section") n.text = rest;
      else if (n.kind === "span") [n.style, n.text] = fields(rest, 1);
      else if (n.kind === "list") n.ordered = rest === "ordered";
      else if (n.kind === "table") n.columns = Number(rest);
      cur.nodes.set(n.id, n);
      if (n.parent) cur.nodes.get(n.parent).kids.push(n.id);
      else cur.root = n.id;
    } else if (f[0] === "attr" && cur && f.length >= 4) {
      cur.nodes.get(Number(f[1])).attrs.set(f[2], f[3]);
    } else if (f[0] === "snag" && f.length >= 2) {
      snags.add(Number(f[1]));
    } else if (f[0] === "stall" && f.length >= 2) {
      stalls.add(Number(f[1]));
    }
  }
  return { docs, snags, stalls };
}

function inline(doc, n) {
  if (n.kind === "span") {
    const w = WRAP[n.style];
    return w + n.text + w;
  }
  return n.kids.map((k) => inline(doc, doc.nodes.get(k))).join("");
}

function lines(doc, n) {
  if (n.kind === "list" || n.kind === "table") return n.kids.map((k) => lines(doc, doc.nodes.get(k))[0]);
  if (n.kind === "item") {
    const lst = doc.nodes.get(n.parent);
    const mark = lst.ordered ? `${lst.kids.indexOf(n.id) + 1}. ` : "- ";
    return [mark + inline(doc, n)];
  }
  return ["|" + n.kids.map((k) => " " + inline(doc, doc.nodes.get(k)) + " |").join("")];
}

// The blocks of a node, each an array of lines; depth counts the sections above it.
function blocks(doc, n, depth) {
  if (n.kind === "section") {
    const out = [["#".repeat(depth + 1) + " " + n.text]];
    for (const k of n.kids) out.push(...blocks(doc, doc.nodes.get(k), depth + 1));
    return out;
  }
  if (n.kind === "root") {
    const out = [];
    for (const k of n.kids) out.push(...blocks(doc, doc.nodes.get(k), depth));
    return out;
  }
  if (n.kids.length === 0) return [];
  return [n.kind === "para" ? [inline(doc, n)] : lines(doc, n)];
}

function render(doc, n) {
  let out;
  if (["root", "section", "para", "list", "table"].includes(n.kind)) {
    let depth = 0;
    for (let p = n.parent; p; p = doc.nodes.get(p).parent) if (doc.nodes.get(p).kind === "section") depth++;
    out = [];
    for (const b of blocks(doc, n, depth)) {
      if (out.length) out.push("");
      out.push(...b);
    }
  } else if (n.kind === "item" || n.kind === "row") {
    out = lines(doc, n);
  } else {
    out = [inline(doc, n)];
  }
  return out.map((x) => x + "\n").join("");
}

function check(ok, what) {
  if (!ok) throw new Invalid(what);
}
const isStr = (s, re) => typeof s === "string" && re.test(s);
const checkName = (s) => check(isStr(s, NAME), `bad document name ${s}`);
const checkText = (s) => check(isStr(s, TEXT), `bad text ${s}`);
const checkKey = (s) => check(isStr(s, KEY), `bad key ${s}`);
const checkValue = (s) => check(isStr(s, VALUE), `bad value ${s}`);
const checkStyle = (s) => check(STYLES.includes(s), `bad style ${s}`);
const checkLimit = (v, hi) => check(Number.isInteger(v) && v >= 1 && v <= hi, `bad limit ${v}`);

function setAttr(n, key, value) {
  if (!n.attrs.has(key) && n.attrs.size >= MAX_ATTRS) throw new Invalid(`node ${n.id} has ${MAX_ATTRS} attributes`);
  n.attrs.set(key, value);
}

// Collects new nodes in a private copy of the document until committed.
class Builder {
  constructor(client, name, doc, base, at, fresh) {
    this._c = client;
    this._name = name;
    this._doc = doc;
    this._stack = [base];
    this._at = at;
    this._fresh = fresh;
    this._closed = false;
    this._broken = false;
    this._made = 0;
    this._last = 0;
  }

  _live() {
    if (this._closed) throw new Invalid("builder is closed");
    if (this._broken) throw new Broken("builder is broken");
  }

  _top() {
    return this._doc.nodes.get(this._stack[this._stack.length - 1]);
  }

  _fits(kind) {
    const top = this._top();
    if (!HOLDS[top.kind].includes(kind)) throw new Nesting(`a ${kind} cannot go in a ${top.kind}`);
    if (kind === "cell" && top.kids.length >= this._doc.columnsOfRow(top)) throw new Nesting("the row is full");
  }

  _make(kind) {
    this._c._made++;
    if (this._c._snags.has(this._c._made)) {
      this._broken = true;
      throw new Broken("the store failed to create a node");
    }
    let at = -1;
    if (this._stack.length === 1 && this._at >= 0) at = this._at++;
    const n = this._doc.add(this._stack[this._stack.length - 1], kind, at);
    this._made++;
    this._last = n.id;
    return n;
  }

  _open(kind, set, checkArg) {
    return this._c._run(() => {
      this._live();
      if (checkArg) checkArg();
      this._fits(kind);
      const n = this._make(kind);
      if (set) set(n);
      this._stack.push(n.id);
      return this;
    });
  }

  _close(kind) {
    return this._c._run(() => {
      this._live();
      const top = this._top();
      if (this._stack.length === 1 || top.kind !== kind) throw new Nesting(`the innermost open node is not a ${kind}`);
      if (kind === "row" && top.kids.length !== this._doc.columnsOfRow(top)) throw new Nesting("the row is not full");
      this._stack.pop();
      return this;
    });
  }

  _span(text, style) {
    const n = this._make("span");
    n.text = text;
    n.style = style;
  }

  _addSpan(text, style) {
    return this._c._run(() => {
      this._live();
      checkText(text);
      checkStyle(style);
      this._fits("span");
      this._span(text, style);
      return this;
    });
  }

  _whole(kind, text) {
    return this._c._run(() => {
      this._live();
      checkText(text);
      this._fits(kind);
      const n = this._make(kind);
      this._stack.push(n.id);
      try {
        this._span(text, "plain");
      } finally {
        this._stack.pop();
      }
      return this;
    });
  }

  _seal() {
    this._live();
    if (this._stack.length > 1) throw new Nesting("a node is still open");
    this._c._tried++;
    if (this._c._stalls.has(this._c._tried)) throw new Busy("the store is busy");
    this._c._docs.set(this._name, this._doc);
    this._discard();
    return this._made;
  }

  _discard() {
    this._closed = true;
    this._c._locks.delete(this._name);
  }

  @@dw_commit() {
    return this._c._run(() => this._seal());
  }

  @@dw_abandon() {
    return this._c._run(() => {
      if (this._closed) throw new Invalid("builder is closed");
      this._discard();
    });
  }

  @@dw_open_section(«title») {
    return this._open("section", (n) => { n.text = title; }, () => checkText(title));
  }

  @@dw_close_section() {
    return this._close("section");
  }

  @@dw_open_para() {
    return this._open("para");
  }

  @@dw_close_para() {
    return this._close("para");
  }

  @@dw_open_list(«ordered») {
    return this._open("list", (n) => { n.ordered = ordered; }, () => check(typeof ordered === "boolean", `bad flag ${ordered}`));
  }

  @@dw_close_list() {
    return this._close("list");
  }

  @@dw_open_item() {
    return this._open("item");
  }

  @@dw_close_item() {
    return this._close("item");
  }

  @@dw_open_table(«columns») {
    return this._open("table", (n) => { n.columns = columns; },
      () => check(Number.isInteger(columns) && columns >= 1 && columns <= 8, `bad column count ${columns}`));
  }

  @@dw_close_table() {
    return this._close("table");
  }

  @@dw_open_row() {
    return this._open("row");
  }

  @@dw_close_row() {
    return this._close("row");
  }

  @@dw_open_cell() {
    return this._open("cell");
  }

  @@dw_close_cell() {
    return this._close("cell");
  }

  @@dw_plain(«text») {
    return this._addSpan(text, "plain");
  }

  @@dw_styled(«text, style») {
    return this._addSpan(text, style);
  }

  @@dw_para(«text») {
    return this._whole("para", text);
  }

  @@dw_item(«text») {
    return this._whole("item", text);
  }

  @@dw_cell(«text») {
    return this._whole("cell", text);
  }

  @@dw_attr(«key, value») {
    return this._c._run(() => {
      this._live();
      checkKey(key);
      checkValue(value);
      if (this._stack.length === 1 && !this._fresh) throw new Nesting("the graft's base is not the builder's");
      setAttr(this._top(), key, value);
      return this;
    });
  }

  @@dw_last_id() {
    return this._c._run(() => {
      this._live();
      return this._last;
    });
  }
}

class Client {
  constructor(text, save) {
    const p = parse(text);
    this._docs = p.docs;
    this._snags = p.snags;
    this._stalls = p.stalls;
    this._locks = new Map();
    this._made = 0;
    this._tried = 0;
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    const out = [];
    for (const name of [...this._docs.keys()].sort(cmp)) {
      const d = this._docs.get(name);
      out.push(`doc ${name} ${d.next}`);
      for (const [n] of d.order()) {
        out.push(line(n));
        for (const k of [...n.attrs.keys()].sort(cmp)) out.push(`attr ${n.id} ${k} ${n.attrs.get(k)}`);
      }
    }
    return out.map((x) => x + "\n").join("");
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  _doc(name) {
    if (!this._docs.has(name)) throw new NotFound(`no document ${name}`);
    return this._docs.get(name);
  }

  _writable(name) {
    if (this._locks.has(name)) throw new Conflict(`document ${name} is locked`);
  }

  _node(doc, node) {
    if (!Number.isInteger(node) || !doc.nodes.has(node)) throw new NotFound(`no node ${node}`);
    return doc.nodes.get(node);
  }

  _start(name) {
    checkName(name);
    if (this._docs.has(name)) throw new Conflict(`document ${name} exists`);
    this._writable(name);
    const doc = new Doc(1);
    doc.add(0, "root");
    const b = new Builder(this, name, doc, doc.root, -1, true);
    this._locks.set(name, b);
    return b;
  }

  static _index(index, count) {
    check(Number.isInteger(index) && index >= -1 && index <= count, `bad index ${index}`);
  }

  _read(doc, node, fn) {
    return this._run(() => {
      checkName(doc);
      const d = this._doc(doc);
      return fn(d, this._node(d, node));
    });
  }

  _edit(doc, node, fn, checkArgs) {
    return this._run(() => {
      checkName(doc);
      if (checkArgs) checkArgs();
      const d = this._doc(doc);
      this._writable(doc);
      return fn(d, this._node(d, node));
    });
  }

  @@dw_docs(«after, limit») {
    return this._run(() => {
      checkLimit(limit, 50);
      return [...this._docs.keys()].filter((n) => n > after).sort(cmp).slice(0, limit);
    });
  }

  @@dw_exists(«doc») {
    return this._run(() => {
      checkName(doc);
      return this._docs.has(doc);
    });
  }

  @@dw_drop(«doc») {
    return this._run(() => {
      checkName(doc);
      this._doc(doc);
      this._writable(doc);
      this._docs.delete(doc);
    });
  }

  @@dw_copy(«src, dst») {
    return this._run(() => {
      checkName(src);
      checkName(dst);
      const d = this._doc(src);
      this._writable(dst);
      if (this._docs.has(dst)) throw new Conflict(`document ${dst} exists`);
      this._docs.set(dst, d.copy());
    });
  }

  @@dw_rename(«src, dst») {
    return this._run(() => {
      checkName(src);
      checkName(dst);
      const d = this._doc(src);
      this._writable(src);
      this._writable(dst);
      if (this._docs.has(dst)) throw new Conflict(`document ${dst} exists`);
      this._docs.delete(src);
      this._docs.set(dst, d);
    });
  }

  @@dw_size(«doc») {
    return this._run(() => {
      checkName(doc);
      return this._doc(doc).nodes.size;
    });
  }

  @@dw_render(«doc, node») {
    return this._read(doc, node, (d, n) => render(d, n));
  }

  @@dw_begin(«doc») {
    return this._run(() => this._start(doc));
  }

  @@dw_graft(«doc, parent, index») {
    return this._run(() => {
      checkName(doc);
      const d = this._doc(doc);
      this._writable(doc);
      const p = this._node(d, parent);
      if (p.kind === "span") throw new Nesting("a span holds no nodes");
      Client._index(index, p.kids.length);
      const b = new Builder(this, doc, d.copy(), parent, index, false);
      this._locks.set(doc, b);
      return b;
    });
  }

  @@dw_build(«doc, plan») {
    return this._run(() => {
      const b = this._start(doc);
      try {
        plan(b);
        return b._seal();
      } finally {
        if (!b._closed) b._discard();
      }
    });
  }

  @@dw_root(«doc») {
    return this._run(() => {
      checkName(doc);
      return this._doc(doc).root;
    });
  }

  @@dw_parent(«doc, node») {
    return this._read(doc, node, (d, n) => n.parent);
  }

  @@dw_children(«doc, node») {
    return this._read(doc, node, (d, n) => [...n.kids]);
  }

  @@dw_kind(«doc, node») {
    return this._read(doc, node, (d, n) => n.kind);
  }

  @@dw_text_of(«doc, node») {
    return this._read(doc, node, (d, n) => {
      if (n.kind !== "section" && n.kind !== "span") throw new Nesting(`a ${n.kind} has no text of its own`);
      return n.text;
    });
  }

  @@dw_style_of(«doc, node») {
    return this._read(doc, node, (d, n) => {
      if (n.kind !== "span") throw new Nesting(`a ${n.kind} has no style`);
      return n.style;
    });
  }

  @@dw_walk(«doc, after, limit») {
    return this._run(() => {
      checkName(doc);
      checkLimit(limit, 50);
      const d = this._doc(doc);
      const order = d.order();
      let start = 0;
      if (after !== 0) {
        this._node(d, after);
        start = order.findIndex(([n]) => n.id === after) + 1;
      }
      return order.slice(start, start + limit).map(([n, depth]) => [n.id, depth, n.kind]);
    });
  }

  @@dw_find(«doc, key, value») {
    return this._run(() => {
      checkName(doc);
      checkKey(key);
      checkValue(value);
      return this._doc(doc).order().filter(([n]) => n.attrs.get(key) === value).map(([n]) => n.id);
    });
  }

  @@dw_get_attr(«doc, node, key») {
    return this._run(() => {
      checkName(doc);
      checkKey(key);
      const d = this._doc(doc);
      const n = this._node(d, node);
      if (!n.attrs.has(key)) throw new NotFound(`node ${node} has no ${key}`);
      return n.attrs.get(key);
    });
  }

  @@dw_attrs(«doc, node») {
    return this._read(doc, node, (d, n) => [...n.attrs.keys()].sort(cmp).map((k) => [k, n.attrs.get(k)]));
  }

  @@dw_set_attr(«doc, node, key, value») {
    return this._edit(doc, node, (d, n) => {
      setAttr(n, key, value);
    }, () => {
      checkKey(key);
      checkValue(value);
    });
  }

  @@dw_del_attr(«doc, node, key») {
    return this._edit(doc, node, (d, n) => {
      if (!n.attrs.has(key)) throw new NotFound(`node ${node} has no ${key}`);
      n.attrs.delete(key);
    }, () => checkKey(key));
  }

  @@dw_set_text(«doc, node, text») {
    return this._edit(doc, node, (d, n) => {
      if (n.kind === "section" || n.kind === "span") {
        n.text = text;
      } else if (n.kind === "para" || n.kind === "item" || n.kind === "cell") {
        for (const k of n.kids) d.nodes.delete(k);
        n.kids = [];
        d.add(n.id, "span").text = text;
      } else {
        throw new Nesting(`a ${n.kind} has no text`);
      }
    }, () => checkText(text));
  }

  @@dw_restyle(«doc, node, style») {
    return this._edit(doc, node, (d, n) => {
      if (n.kind !== "span") throw new Nesting(`a ${n.kind} has no style`);
      n.style = style;
    }, () => checkStyle(style));
  }

  @@dw_insert_para(«doc, parent, index, text») {
    return this._edit(doc, parent, (d, p) => {
      if (!HOLDS[p.kind].includes("para")) throw new Nesting(`a ${p.kind} cannot hold a para`);
      Client._index(index, p.kids.length);
      const para = d.add(p.id, "para", index);
      d.add(para.id, "span").text = text;
      return para.id;
    }, () => checkText(text));
  }

  @@dw_delete(«doc, node») {
    return this._edit(doc, node, (d, n) => {
      if (n.kind === "root" || n.kind === "cell") throw new Nesting(`a ${n.kind} cannot be deleted`);
      const gone = d.order(n.id);
      const kids = d.nodes.get(n.parent).kids;
      kids.splice(kids.indexOf(n.id), 1);
      for (const [m] of gone) d.nodes.delete(m.id);
      return gone.length;
    });
  }

  @@dw_move(«doc, node, parent, index») {
    return this._run(() => {
      checkName(doc);
      const d = this._doc(doc);
      this._writable(doc);
      const n = this._node(d, node);
      const p = this._node(d, parent);
      if (n.kind === "root" || n.kind === "cell") throw new Nesting(`a ${n.kind} cannot be moved`);
      for (let up = p.id; up; up = d.nodes.get(up).parent) {
        if (up === n.id) throw new Nesting("cannot move a node into itself");
      }
      if (!HOLDS[p.kind].includes(n.kind)) throw new Nesting(`a ${n.kind} cannot go in a ${p.kind}`);
      if (n.kind === "row" && p.columns !== d.columnsOfRow(n)) throw new Nesting("the tables have different column counts");
      Client._index(index, p.kids.length - (p.kids.includes(n.id) ? 1 : 0));
      const old = d.nodes.get(n.parent).kids;
      old.splice(old.indexOf(n.id), 1);
      if (index < 0) p.kids.push(n.id);
      else p.kids.splice(index, 0, n.id);
      n.parent = p.id;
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

module.exports = { connect, LibError, Invalid, NotFound, Conflict, Nesting, Broken, Busy };
