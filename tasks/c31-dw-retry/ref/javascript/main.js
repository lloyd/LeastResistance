"use strict";
const docweave = require("./docweave");

function planFor(body) {
  return (b) => {
    let section = false;
    let listing = false;
    for (const line of body) {
      if (line.startsWith("- ")) {
        if (!listing) {
          b.@@dw_open_list(«false»);
          listing = true;
        }
        const text = line.slice(2);
        b.@@dw_item(«text»);
        continue;
      }
      if (line.startsWith("@") && line.includes("=")) {
        const eq = line.indexOf("=");
        const key = line.slice(1, eq);
        const value = line.slice(eq + 1);
        b.@@dw_attr(«key, value»);
        continue;
      }
      if (listing) {
        b.@@dw_close_list();
        listing = false;
      }
      if (line.startsWith("# ")) {
        if (section) b.@@dw_close_section();
        const title = line.slice(2);
        b.@@dw_open_section(«title»);
        section = true;
      } else {
        b.@@dw_para(«line»);
      }
    }
    if (listing) b.@@dw_close_list();
    if (section) b.@@dw_close_section();
  };
}

function make(client, name, body) {
  let last = null;
  for (let attempt = 1; attempt <= 3; attempt++) {
    try {
      const made = client.@@dw_build(«name, planFor(body)»);
      return `${name}: ${made} nodes, attempt ${attempt}`;
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      if (e.code !== "broken" && e.code !== "busy") return `${name}: ${e.code}`;
      last = e.code;
    }
  }
  return `${name}: gave up (${last})`;
}

const client = docweave.connect();
const out = [];
let head = null;
let body = [];
const lines = require("fs").readFileSync(0, "utf8").split("\n");
if (lines[lines.length - 1] === "") lines.pop();
for (const line of lines) {
  if (head === null) {
    head = line.split(" ");
    body = [];
    continue;
  }
  if (line !== "end") {
    body.push(line);
    continue;
  }
  const [op, name] = head;
  head = null;
  if (op === "redo") {
    try {
      if (client.@@dw_exists(«name»)) client.@@dw_drop(«name»);
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      out.push(`${name}: ${e.code}`);
      continue;
    }
  }
  out.push(make(client, name, body));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
