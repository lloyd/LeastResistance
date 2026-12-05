const data = require('fs').readFileSync(0, 'utf8');
let pos = 0;
// Times reach 2e14 at most, so plain numbers stay exact.
function next() {
  while (data.charCodeAt(pos) < 48) pos++;
  let v = 0;
  for (let c = data.charCodeAt(pos); c >= 48; c = data.charCodeAt(++pos)) v = v * 10 + (c - 48);
  return v;
}

const n = next();
const q = next();
const arrive = new Float64Array(n);
const rem = new Float64Array(n);
for (let i = 0; i < n; i++) {
  arrive[i] = next();
  rem[i] = next();
}

// Array.prototype.shift copies the whole array once it is large, so the queue
// is a ring buffer; it never holds more than n jobs.
const ring = new Int32Array(n + 1);
let head = 0;
let tail = 0;
let size = 0;
const push = (j) => {
  ring[tail] = j;
  tail = tail === n ? 0 : tail + 1;
  size++;
};

const out = [];
let nxt = 0;
let t = 0;
let done = 0;
while (done < n) {
  while (nxt < n && arrive[nxt] <= t) push(nxt++);
  if (size === 0) {
    t = arrive[nxt];
    continue;
  }
  const j = ring[head];
  head = head === n ? 0 : head + 1;
  size--;
  const r = rem[j] < q ? rem[j] : q;
  t += r;
  rem[j] -= r;
  while (nxt < n && arrive[nxt] <= t) push(nxt++);
  if (rem[j] > 0) push(j);
  else {
    done++;
    out.push(`${j + 1} ${t}`);
  }
}
process.stdout.write(out.join('\n') + '\n');
