import sys

M64 = (1 << 64) - 1
GOLDEN = 0x9E3779B97F4A7C15


def mix64(x):
    z = (x + GOLDEN) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


lines = sys.stdin.read().split("\n")
d, w, seed, mode, q = lines[0].split()
w = int(w)
seeds = [mix64((int(seed) + j * GOLDEN) & M64) for j in range(int(d))]
rows, out = [[0] * w for _ in seeds], []
for line in lines[1:int(q) + 1]:
    op = line.split()
    if op[0] == "dump":
        out += [" ".join(map(str, r)) for r in rows]
        continue
    x = int(op[1])
    cells = [(r, mix64(x ^ s) % w) for r, s in zip(rows, seeds, strict=True)]
    est = min(r[c] for r, c in cells)
    if op[0] == "est":
        out.append(str(est))
    elif mode == "plain":
        for r, c in cells:
            r[c] += int(op[2])
    else:
        for r, c in cells:
            r[c] = max(r[c], est + int(op[2]))
sys.stdout.write("".join(s + "\n" for s in out))
