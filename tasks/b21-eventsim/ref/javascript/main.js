const tok = require("fs").readFileSync(0, "utf8").trim().split(/\s+/);
const [n, c, k] = tok.slice(0, 3).map(Number);
const [amax, smax] = [BigInt(tok[3]), BigInt(tok[4])];
const M64 = (1n << 64n) - 1n;
let state = BigInt(tok[5]);
const next = () => {
  state = (state + 0x9e3779b97f4a7c15n) & M64;
  let z = state;
  z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & M64;
  z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & M64;
  return z ^ (z >> 31n);
};
const arr = [0], svc = [0];
for (let i = 1; i <= n; i++) {
  arr.push(arr[i - 1] + Number(next() % amax));
  svc.push(1 + Number(next() % smax));
}

// Events are [time, seq, customer, server]; server 0 marks an arrival.
const heap = [];
const less = (a, b) => a[0] < b[0] || (a[0] === b[0] && a[1] < b[1]);
let seq = 0;
const schedule = (t, i, s) => {
  heap.push([t, seq++, i, s]);
  for (let j = heap.length - 1; j > 0 && less(heap[j], heap[(j - 1) >> 1]); j = (j - 1) >> 1)
    [heap[j], heap[(j - 1) >> 1]] = [heap[(j - 1) >> 1], heap[j]];
};
const pop = () => {
  const top = heap[0], last = heap.pop();
  if (heap.length) {
    heap[0] = last;
    for (let i = 0, ch; (ch = 2 * i + 1) < heap.length; i = ch) {
      if (ch + 1 < heap.length && less(heap[ch + 1], heap[ch])) ch++;
      if (!less(heap[ch], heap[i])) break;
      [heap[ch], heap[i]] = [heap[i], heap[ch]];
    }
  }
  return top;
};

const gcd = (a, b) => (b ? gcd(b, a % b) : a);
const frac = (a, b) => `${a / gcd(a, b)}/${b / gcd(a, b)}`;
const out = [], served = new Array(c + 1).fill(0), busy = new Array(c + 1).fill(0);
const idle = new Array(c + 1).fill(true), queue = [];
let qhead = 0, qmax = 0, rejected = 0, now = 0, waitTotal = 0, waitMax = 0;
const start = (i, s) => {
  out.push(`${now} start ${i} ${s}`);
  idle[s] = false;
  served[s]++;
  busy[s] += svc[i];
  waitTotal += now - arr[i];
  waitMax = Math.max(waitMax, now - arr[i]);
  schedule(now + svc[i], i, s);
};
schedule(arr[1], 1, 0);
while (heap.length) {
  const [t, , i, s] = pop();
  now = t;
  if (s) {
    out.push(`${now} depart ${i} ${s}`);
    idle[s] = true;
    if (qhead < queue.length) start(queue[qhead++], s);
    continue;
  }
  out.push(`${now} arrive ${i}`);
  if (i < n) schedule(arr[i + 1], i + 1, 0);
  const free = idle.indexOf(true, 1);
  if (free > 0) start(i, free);
  else if (queue.length - qhead < k) {
    queue.push(i);
    qmax = Math.max(qmax, queue.length - qhead);
    out.push(`${now} queue ${i}`);
  } else {
    rejected++;
    out.push(`${now} reject ${i}`);
  }
}
const x = served.reduce((a, b) => a + b);
out.push(`served ${x} rejected ${rejected}`, `wait total ${waitTotal} max ${waitMax} mean ${frac(waitTotal, x)}`);
out.push(`queue max ${qmax}`, `end ${now}`);
for (let s = 1; s <= c; s++) out.push(`server ${s} served ${served[s]} busy ${busy[s]} utilization ${frac(busy[s], now)}`);
process.stdout.write(out.join("\n") + "\n");
