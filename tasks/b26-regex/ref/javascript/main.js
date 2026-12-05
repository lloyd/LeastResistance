const ALL = (1 << 26) - 1;
const code = (c) => c.charCodeAt(0) - 97;

function compile(text) {
  const pat = text + "\0", mask = [], out = [], eps = [];
  let pos = 0;
  const node = (m = 0, o = -1) => {
    mask.push(m);
    out.push(o);
    eps.push([]);
    return mask.length - 1;
  };
  function alt() {
    let [s, e] = seq();
    while (pat[pos] === "|") {
      pos++;
      const [gs, ge] = seq(), s2 = node(), e2 = node();
      eps[s2].push(s, gs);
      eps[e].push(e2);
      eps[ge].push(e2);
      [s, e] = [s2, e2];
    }
    return [s, e];
  }
  function seq() {
    const s = node();
    let e = s;
    while (!"|)\0".includes(pat[pos])) {
      const [gs, ge] = piece();
      eps[e].push(gs);
      e = ge;
    }
    return [s, e];
  }
  function piece() {
    const [s, e] = atom(), q = pat[pos];
    if (q === "*") {
      pos++;
      const s2 = node(), e2 = node();
      eps[s2].push(s, e2);
      eps[e].push(s, e2);
      return [s2, e2];
    }
    if (q === "+") {
      pos++;
      const e2 = node();
      eps[e].push(s, e2);
      return [s, e2];
    }
    if (q === "?") {
      pos++;
      const s2 = node();
      eps[s2].push(s, e);
      return [s2, e];
    }
    return [s, e];
  }
  function atom() {
    const c = pat[pos++];
    if (c === "(") {
      const f = alt();
      pos++;
      return f;
    }
    let m;
    if (c === ".") m = ALL;
    else if (c !== "[") m = 1 << code(c);
    else {
      const neg = pat[pos] === "^";
      if (neg) pos++;
      m = 0;
      while (pat[pos] !== "]") {
        const lo = code(pat[pos]);
        let hi = lo;
        if (pat[pos + 1] === "-") {
          hi = code(pat[pos + 2]);
          pos += 2;
        }
        pos++;
        for (let k = lo; k <= hi; k++) m |= 1 << k;
      }
      pos++;
      if (neg) m = ALL & ~m;
    }
    const e = node();
    return [node(m, e), e];
  }
  const [start, accept] = alt();
  return { start, accept, mask, out, eps };
}

function search(nfa, s) {
  const closure = (states) => {
    const seen = new Set(states), stack = [...states];
    while (stack.length) {
      for (const t of nfa.eps[stack.pop()]) {
        if (!seen.has(t)) {
          seen.add(t);
          stack.push(t);
        }
      }
    }
    return seen;
  };
  for (let i = 0; i <= s.length; i++) {
    let cur = closure([nfa.start]);
    let best = cur.has(nfa.accept) ? i : -1;
    for (let j = i; j < s.length && cur.size; j++) {
      const bit = 1 << code(s[j]);
      cur = closure([...cur].filter((t) => nfa.mask[t] & bit).map((t) => nfa.out[t]));
      if (cur.has(nfa.accept)) best = j + 1;
    }
    if (best >= 0) return `${i} ${best}`;
  }
  return "none";
}

const lines = require("fs").readFileSync(0, "utf8").split("\n");
const res = [];
for (let k = 0; k < +lines[0]; k++) res.push(search(compile(lines[2 * k + 1]), lines[2 * k + 2]));
process.stdout.write(res.join("\n") + "\n");
