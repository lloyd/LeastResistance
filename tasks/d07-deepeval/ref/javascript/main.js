const data = require('fs').readFileSync(0, 'latin1');
const M = 1000003;

// Nesting reaches hundreds of thousands of levels, deeper than V8's call
// stack, so open expressions live on explicit stacks.
let cap = 1024;
let ops = new Uint8Array(cap);
let accs = new Int32Array(cap);
let counts = new Int32Array(cap);

function grow() {
  cap *= 2;
  const o = new Uint8Array(cap);
  o.set(ops);
  ops = o;
  const a = new Int32Array(cap);
  a.set(accs);
  accs = a;
  const c = new Int32Array(cap);
  c.set(counts);
  counts = c;
}

function fold(op, acc, v) {
  switch (op) {
    case 0: return (acc + v) % M;
    case 1: return (acc * v) % M;
    case 2: return (acc - v + M) % M;
    case 3: return acc > v ? acc : v;
    default: return acc < v ? acc : v;
  }
}

let pos = 0;
function readLine() {
  const end = data.indexOf('\n', pos);
  const s = pos;
  pos = end + 1;
  return [s, end];
}

const [s0, e0] = readLine();
const t = Number(data.slice(s0, e0));
const out = [];
for (let k = 0; k < t; k++) {
  const [s, e] = readLine();
  let sp = 0;
  let result = 0;
  let i = s;
  while (i < e) {
    let c = data.charCodeAt(i);
    if (c === 32) {
      i++;
      continue;
    }
    if (c === 40) {
      if (sp === cap) grow();
      const o = data.charCodeAt(i + 1);
      let op;
      if (o === 43) op = 0;
      else if (o === 42) op = 1;
      else if (o === 45) op = 2;
      else op = data.charCodeAt(i + 2) === 97 ? 3 : 4;
      ops[sp] = op;
      counts[sp] = 0;
      sp++;
      i += op >= 3 ? 4 : 2;
      continue;
    }
    let v = 0;
    while (c >= 48 && c <= 57) {
      v = v * 10 + (c - 48);
      c = data.charCodeAt(++i);
    }
    for (;;) {
      if (sp === 0) {
        result = v;
        break;
      }
      const top = sp - 1;
      accs[top] = counts[top] === 0 ? v : fold(ops[top], accs[top], v);
      counts[top]++;
      if (i >= e || data.charCodeAt(i) !== 41) break;
      i++;
      sp--;
      v = accs[sp];
      if (ops[sp] === 2 && counts[sp] === 1) v = (M - v) % M;
    }
  }
  out.push(result);
}
process.stdout.write(out.join('\n') + '\n');
