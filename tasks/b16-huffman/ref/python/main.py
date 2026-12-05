import sys

lines = sys.stdin.read().split("\n")
if lines[0] == "encode":
    text = lines[1]
    syms = sorted(set(text))
    freq = [text.count(c) for c in syms]
else:
    m = int(lines[1])
    rows = [lines[2 + i].split() for i in range(m)]
    syms = [chr(int(b)) for b, _ in rows]
    freq = [int(f) for _, f in rows]
m = len(syms)
weight, kids, live = freq[:], [], list(range(m))
while len(live) > 1:
    x = min(live, key=lambda i: (weight[i], i))
    live.remove(x)
    y = min(live, key=lambda i: (weight[i], i))
    live.remove(y)
    kids.append((x, y))
    weight.append(weight[x] + weight[y])
    live.append(len(weight) - 1)
code = [""] * len(weight) if kids else ["0"]
for node in range(len(weight) - 1, m - 1, -1):
    x, y = kids[node - m]
    code[x], code[y] = code[node] + "0", code[node] + "1"

if lines[0] == "encode":
    table = dict(zip(syms, code, strict=False))
    bits = "".join(table[c] for c in text)
    padded = bits + "0" * (-len(bits) % 8)
    print(m)
    for c, f, k in zip(syms, freq, code, strict=False):
        print(ord(c), f, k)
    print(len(bits))
    print(f"{int(padded, 2):0{len(padded) // 4}x}")
else:
    nbits, hexs = int(lines[2 + m]), lines[3 + m]
    bits = f"{int(hexs, 16):0{len(hexs) * 4}b}"[:nbits]
    if not kids:
        print(syms[0] * nbits)
    else:
        root, out = len(weight) - 1, []
        node = root
        for b in bits:
            node = kids[node - m][b == "1"]
            if node < m:
                out.append(syms[node])
                node = root
        print("".join(out))
