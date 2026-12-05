const data = require('fs').readFileSync(0);

// Splicing one string copies the whole text on every edit; two byte stacks
// that meet at the cursor make every edit cost only the characters it
// touches. The text after the cursor is kept reversed, its first character last.
let left = new Uint8Array(1 << 16);
let right = new Uint8Array(1 << 16);
let out = new Uint8Array(1 << 16);
let nl = 0;
let nr = 0;
let no = 0;

function grown(a, need) {
  let cap = a.length;
  while (cap < need) cap *= 2;
  const b = new Uint8Array(cap);
  b.set(a);
  return b;
}

let pos = 0;
function readInt() {
  let v = 0;
  for (let c = data[pos]; c >= 48 && c <= 57; c = data[++pos]) v = v * 10 + (c - 48);
  return v;
}

const q = readInt();
pos++;
for (let n = 0; n < q; n++) {
  const cmd = data[pos];
  pos += 2;
  if (cmd === 105) {
    let end = pos;
    while (data[end] !== 10) end++;
    if (nl + end - pos > left.length) left = grown(left, nl + end - pos);
    left.set(data.subarray(pos, end), nl);
    nl += end - pos;
    pos = end + 1;
    continue;
  }
  let k = readInt();
  pos++;
  if (cmd === 108) {
    k = Math.min(k, nl);
    if (nr + k > right.length) right = grown(right, nr + k);
    for (let j = 0; j < k; j++) right[nr++] = left[--nl];
  } else if (cmd === 114) {
    k = Math.min(k, nr);
    if (nl + k > left.length) left = grown(left, nl + k);
    for (let j = 0; j < k; j++) left[nl++] = right[--nr];
  } else if (cmd === 98) {
    nl -= Math.min(k, nl);
  } else if (cmd === 100) {
    nr -= Math.min(k, nr);
  } else {
    k = Math.min(k, nr);
    if (no + k + 1 > out.length) out = grown(out, no + k + 1);
    for (let j = 0; j < k; j++) out[no++] = right[nr - 1 - j];
    out[no++] = 10;
  }
}
if (no + nl + nr + 1 > out.length) out = grown(out, no + nl + nr + 1);
out.set(left.subarray(0, nl), no);
no += nl;
for (let j = nr - 1; j >= 0; j--) out[no++] = right[j];
out[no++] = 10;
process.stdout.write(out.subarray(0, no));
