import sys

M64 = (1 << 64) - 1
EMPTY, TOMB = 0, 1


def mix64(x):
    z = (x + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


def place(state, keys, vals, k, v):
    m = len(state)
    i, j = mix64(k & M64) & (m - 1), 0
    while state[i] != EMPTY:
        j += 1
        i = (i + j) & (m - 1)
    state[i], keys[i], vals[i] = 2, k, v


m, live, tomb = 8, 0, 0
state, keys, vals = [EMPTY] * m, [0] * m, [0] * m
out = []
lines = sys.stdin.read().split("\n")
for line in lines[1:int(lines[0]) + 1]:
    op = line.split()
    if op[0] == "dump":
        cells = [".#"[s] if s < 2 else f"{k}={v}" for s, k, v in zip(state, keys, vals, strict=True)]
        out.append(f"size {m} live {live} tomb {tomb}: " + " ".join(cells))
        continue
    k = int(op[1])
    i, j, first = mix64(k & M64) & (m - 1), 0, -1
    while state[i] != EMPTY and not (state[i] == 2 and keys[i] == k):
        if state[i] == TOMB and first < 0:
            first = i
        j += 1
        i = (i + j) & (m - 1)
    found = state[i] != EMPTY
    if op[0] == "get":
        out.append(str(vals[i]) if found else "missing")
    elif op[0] == "del":
        if found:
            state[i], live, tomb = TOMB, live - 1, tomb + 1
        out.append("deleted" if found else "missing")
    elif found:
        vals[i] = int(op[2])
        out.append("updated")
    else:
        if 4 * (live + tomb + 1) > 3 * m:
            m = 8
            while m < 2 * (live + 1):
                m *= 2
            old = [(k2, v2) for s, k2, v2 in zip(state, keys, vals, strict=True) if s == 2]
            state, keys, vals, tomb = [EMPTY] * m, [0] * m, [0] * m, 0
            for k2, v2 in old:
                place(state, keys, vals, k2, v2)
            place(state, keys, vals, k, int(op[2]))
        else:
            if first >= 0:
                i, tomb = first, tomb - 1
            state[i], keys[i], vals[i] = 2, k, int(op[2])
        live += 1
        out.append("inserted")
sys.stdout.write("".join(s + "\n" for s in out))
