"use strict";
const docweave = require("./docweave");

const STYLES = { "*": "bold", _: "italic", "`": "code" };

function segments(text) {
  const out = [];
  let plain = "";
  let i = 0;
  while (i < text.length) {
    const ch = text[i];
    const j = ch in STYLES ? text.indexOf(ch, i + 1) : -1;
    if (j > i + 1) {
      if (plain) out.push(["plain", plain]);
      plain = "";
      out.push([STYLES[ch], text.slice(i + 1, j)]);
      i = j + 1;
    } else {
      plain += ch;
      i++;
    }
  }
  if (plain) out.push(["plain", plain]);
  return out;
}

function classify(line) {
  const level = line.length - line.replace(/^#+/, "").length;
  if (level && line[level] === " ") return ["heading", [level, line.slice(level + 1)]];
  if (line.startsWith("- ")) return ["bullet", line.slice(2)];
  const m = /^\d+\. /.exec(line);
  if (m) return ["ordered", line.slice(m[0].length)];
  if (line.length >= 4 && line.startsWith("| ") && line.endsWith(" |")) return ["row", line.slice(2, -2).split(" | ")];
  if (line.startsWith("@") && line.includes("=")) {
    const eq = line.indexOf("=");
    return ["attr", [line.slice(1, eq), line.slice(eq + 1)]];
  }
  return ["para", line];
}

class Import {
  constructor(builder) {
    this.b = builder;
    this.sections = 0;
    this.block = null;
  }

  inline(kind, text) {
    const b = this.b;
    const segs = segments(text);
    if (segs.length === 1 && segs[0][0] === "plain") {
      const t = segs[0][1];
      if (kind === "para") b.@@dw_para(«t»);
      else if (kind === "item") b.@@dw_item(«t»);
      else b.@@dw_cell(«t»);
      return;
    }
    if (kind === "para") b.@@dw_open_para();
    else if (kind === "item") b.@@dw_open_item();
    else b.@@dw_open_cell();
    for (const [style, t] of segs) {
      if (style === "plain") b.@@dw_plain(«t»);
      else b.@@dw_styled(«t, style»);
    }
    if (kind === "para") b.@@dw_close_para();
    else if (kind === "item") b.@@dw_close_item();
    else b.@@dw_close_cell();
  }

  endBlock() {
    if (this.block === "row") this.b.@@dw_close_table();
    else if (this.block) this.b.@@dw_close_list();
    this.block = null;
  }

  line(kind, arg) {
    const b = this.b;
    if (kind === "attr") {
      const [key, value] = arg;
      b.@@dw_attr(«key, value»);
      return;
    }
    if (kind === "bullet" || kind === "ordered" || kind === "row") {
      if (this.block !== kind) {
        this.endBlock();
        if (kind === "row") b.@@dw_open_table(«arg.length»);
        else b.@@dw_open_list(«kind === "ordered"»);
        this.block = kind;
      }
      if (kind === "row") {
        b.@@dw_open_row();
        for (const cell of arg) this.inline("cell", cell);
        b.@@dw_close_row();
      } else {
        this.inline("item", arg);
      }
      return;
    }
    this.endBlock();
    if (kind === "heading") {
      const [level, title] = arg;
      for (; this.sections >= level; this.sections--) b.@@dw_close_section();
      b.@@dw_open_section(«title»);
      this.sections++;
    } else {
      this.inline("para", arg);
    }
  }

  finish() {
    this.endBlock();
    for (; this.sections > 0; this.sections--) this.b.@@dw_close_section();
    return this.b.@@dw_commit();
  }
}

const client = docweave.connect();
const out = [];
let name = null;
let imp = null;
const lines = require("fs").readFileSync(0, "utf8").split("\n");
if (lines[lines.length - 1] === "") lines.pop();
lines.forEach((line, i) => {
  const n = i + 1;
  if (name === null) {
    name = line.slice(line.indexOf(" ") + 1);
    try {
      imp = new Import(client.@@dw_begin(«name»));
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      out.push(`${name}: ${e.code} at line ${n}`);
      imp = null;
    }
    return;
  }
  if (line === "end") {
    if (imp) {
      try {
        out.push(`${name}: ${imp.finish()} nodes`);
      } catch (e) {
        if (!(e instanceof docweave.LibError)) throw e;
        out.push(`${name}: ${e.code} at line ${n}`);
        imp.b.@@dw_abandon();
      }
    }
    name = null;
    return;
  }
  if (!imp) return;
  try {
    imp.line(...classify(line));
  } catch (e) {
    if (!(e instanceof docweave.LibError)) throw e;
    out.push(`${name}: ${e.code} at line ${n}`);
    imp.b.@@dw_abandon();
    imp = null;
  }
});
process.stdout.write(out.map((x) => x + "\n").join(""));
