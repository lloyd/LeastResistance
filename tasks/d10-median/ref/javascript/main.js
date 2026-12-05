const data = require('fs').readFileSync(0);

// A sorted array would shift (splice) up to half a million entries on every
// add; two binary heaps make each command O(log n). JavaScript has no heap,
// so this is a min-heap on a typed array; low stores negated values, so it
// acts as a max-heap holding the smaller ceil(m/2) values, its top the median.
class MinHeap {
  constructor(cap) {
    this.a = new Int32Array(cap);
    this.n = 0;
  }
  push(v) {
    const a = this.a;
    let i = this.n++;
    while (i > 0) {
      const p = (i - 1) >> 1;
      if (a[p] <= v) break;
      a[i] = a[p];
      i = p;
    }
    a[i] = v;
  }
  pop() {
    const a = this.a;
    const top = a[0];
    const v = a[--this.n];
    const n = this.n;
    let i = 0;
    for (;;) {
      let c = 2 * i + 1;
      if (c >= n) break;
      if (c + 1 < n && a[c + 1] < a[c]) c++;
      if (a[c] >= v) break;
      a[i] = a[c];
      i = c;
    }
    a[i] = v;
    return top;
  }
}

let pos = 0;
function readInt() {
  let v = 0;
  for (let c = data[pos]; c >= 48 && c <= 57; c = data[++pos]) v = v * 10 + (c - 48);
  return v;
}

const q = readInt();
pos++;
const low = new MinHeap(q + 1);
const high = new MinHeap(q + 1);
const out = [];
for (let k = 0; k < q; k++) {
  const c = data[pos];
  if (c === 63) {
    out.push(-low.a[0]);
    pos += 2;
    continue;
  }
  if (c === 45) {
    low.pop();
    pos += 2;
  } else {
    const x = readInt();
    pos++;
    if (low.n > 0 && x > -low.a[0]) high.push(x);
    else low.push(-x);
  }
  if (low.n > high.n + 1) high.push(-low.pop());
  else if (low.n < high.n) low.push(-high.pop());
}
process.stdout.write(out.join('\n') + '\n');
