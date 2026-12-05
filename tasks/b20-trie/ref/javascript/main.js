const ABC = "abcdefghijklmnopqrstuvwxyz";
const node = () => ({ kids: new Map(), count: 0, end: false });
let root = node(), nodes = 1;

function find(p) {
  let n = root;
  for (const ch of p) if (!(n = n.kids.get(ch))) return null;
  return n;
}

function remove(p, k) {
  let n = root;
  for (const ch of p) {
    n.count -= k;
    const c = n.kids.get(ch);
    if (c.count === k) {
      const stack = [c];
      while (stack.length) {
        nodes--;
        stack.push(...stack.pop().kids.values());
      }
      n.kids.delete(ch);
      return;
    }
    n = c;
  }
  n.count -= k;
  n.end = false;
}

function ser(n, parts) {
  for (const ch of ABC) {
    const c = n.kids.get(ch);
    if (!c) continue;
    parts.push(c.end ? ch + "*" : ch);
    if (c.kids.size) {
      parts.push("(");
      ser(c, parts);
      parts.push(")");
    }
  }
  return parts;
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const out = [];
for (const line of lines.slice(1, +lines[0] + 1)) {
  const [op, a = "", b = ""] = line.split(" ");
  if (op === "insert") {
    const f = find(a);
    if (f && f.end) {
      out.push("exists");
      continue;
    }
    let n = root;
    for (const ch of a) {
      n.count++;
      if (!n.kids.has(ch)) {
        n.kids.set(ch, node());
        nodes++;
      }
      n = n.kids.get(ch);
    }
    n.count++;
    n.end = true;
    out.push("added");
  } else if (op === "delete") {
    const f = find(a);
    if (f && f.end) {
      remove(a, 1);
      out.push("deleted");
    } else out.push("missing");
  } else if (op === "prune" || op === "count") {
    const f = find(a);
    const k = f ? f.count : 0;
    if (op === "prune" && k) {
      if (a) remove(a, k);
      else [root, nodes] = [node(), 1];
    }
    out.push(k);
  } else if (op === "list") {
    const f = find(b), words = [];
    const stack = f ? [[f, b]] : [];
    while (stack.length && words.length < +a) {
      const [m, s] = stack.pop();
      if (m.end) words.push(s);
      for (let i = 25; i >= 0; i--) {
        const c = m.kids.get(ABC[i]);
        if (c) stack.push([c, s + ABC[i]]);
      }
    }
    out.push(words.length ? words.join(" ") : "none");
  } else if (op === "nodes") out.push(nodes);
  else out.push(("trie: " + ser(root, []).join("")).trimEnd());
}
process.stdout.write(out.join("\n") + "\n");
