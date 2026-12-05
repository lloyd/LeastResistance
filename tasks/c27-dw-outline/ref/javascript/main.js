"use strict";
const docweave = require("./docweave");

const PAGE = 50;
const client = docweave.connect();
const out = [];

function* names(lines) {
  for (const line of lines) {
    if (line !== "*") {
      yield line;
      continue;
    }
    let after = "";
    for (;;) {
      const page = client.@@dw_docs(«after, PAGE»);
      yield* page;
      if (page.length < PAGE) break;
      after = page[page.length - 1];
    }
  }
}

function walk(name) {
  const steps = [];
  let after = 0;
  for (;;) {
    const page = client.@@dw_walk(«name, after, PAGE»);
    steps.push(...page);
    if (page.length < PAGE) return steps;
    after = page[page.length - 1][0];
  }
}

function outline(name) {
  let steps;
  try {
    steps = walk(name);
  } catch (e) {
    if (e instanceof docweave.Invalid) out.push(`${name}: invalid`);
    else if (e instanceof docweave.NotFound) out.push(`${name}: not_found`);
    else throw e;
    return;
  }
  out.push(`${name}: ${steps.length} nodes`);
  const numbers = [];
  const last = [];
  const rows = [];
  const paras = new Map();
  for (const [node, depth, kind] of steps) {
    last[depth] = [node, kind];
    if (kind === "section") {
      numbers.length = Math.min(numbers.length, depth);
      if (numbers.length === depth) numbers[depth - 1]++;
      else numbers.push(1);
      rows.push([node, numbers.join("."), client.@@dw_text_of(«name, node»)]);
    } else if (kind === "para" && last[depth - 1][1] === "section") {
      const parent = last[depth - 1][0];
      paras.set(parent, (paras.get(parent) || 0) + 1);
    }
  }
  for (const [node, number, title] of rows) out.push(`${number} ${title} (${paras.get(node) || 0})`);
}

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l !== "");
for (const name of names(lines)) outline(name);
process.stdout.write(out.map((x) => x + "\n").join(""));
