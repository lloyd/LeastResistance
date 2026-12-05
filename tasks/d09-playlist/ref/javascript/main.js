const lines = require('fs').readFileSync(0, 'latin1').split('\n');
const q = Number(lines[0]);

// An array would make every lookup by name and every insertion in the middle
// O(n) (indexOf, splice); a linked list over slots, found through a Map, makes
// each command O(1). Slot 0 is the sentinel before the first track and after
// the last; a name keeps its slot after deletion.
const slot = new Map();
const names = [''];
const nxt = new Int32Array(q + 1);
const prv = new Int32Array(q + 1);

function slotOf(name) {
  let s = slot.get(name);
  if (s === undefined) {
    s = names.length;
    names.push(name);
    slot.set(name, s);
  }
  return s;
}
function linkAfter(x, y) {
  const z = nxt[y];
  nxt[y] = x;
  prv[x] = y;
  nxt[x] = z;
  prv[z] = x;
}
function unlink(x) {
  nxt[prv[x]] = nxt[x];
  prv[nxt[x]] = prv[x];
}

const out = [];
for (let n = 1; n <= q; n++) {
  const cmd = lines[n].split(' ');
  const op = cmd[0];
  const x = slotOf(cmd[1]);
  if (op === 'add') linkAfter(x, prv[0]);
  else if (op === 'ins') linkAfter(x, slot.get(cmd[2]));
  else if (op === 'del') unlink(x);
  else if (op === 'mv') {
    const y = slot.get(cmd[2]);
    if (prv[x] !== y) {
      unlink(x);
      linkAfter(x, y);
    }
  } else if (op === 'top') {
    unlink(x);
    linkAfter(x, 0);
  } else {
    const k = Number(cmd[2]);
    const seen = [];
    for (let s = x; s !== 0 && seen.length < k; s = nxt[s]) seen.push(names[s]);
    out.push(seen.join(' '));
  }
}
const items = [];
for (let s = nxt[0]; s !== 0; s = nxt[s]) items.push(names[s]);
out.push(String(items.length));
for (const name of items) out.push(name);
process.stdout.write(out.join('\n') + '\n');
