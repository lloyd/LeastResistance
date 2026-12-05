import sys

M64 = (1 << 64) - 1
MAXLEVEL = 8


def main():
    lines = sys.stdin.read().split("\n")
    seed, q = map(int, lines[0].split())
    state = seed
    key, nxt = [0], [[0] * MAXLEVEL]
    out = []

    def rand():
        nonlocal state
        state = (state + 0x9E3779B97F4A7C15) & M64
        z = state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
        return z ^ (z >> 31)

    def height():
        h = MAXLEVEL
        while h and not nxt[0][h - 1]:
            h -= 1
        return h

    def walk(k):
        upd, x, steps = [0] * MAXLEVEL, 0, 0
        for lv in range(height() - 1, -1, -1):
            while nxt[x][lv] and key[nxt[x][lv]] < k:
                x = nxt[x][lv]
                steps += 1
            upd[lv] = x
        y = nxt[x][0]
        return upd, steps, y if y and key[y] == k else 0

    for line in lines[1:1 + q]:
        op, *arg = line.split()
        if op == "dump":
            h = height()
            if not h:
                out.append("empty")
            for lv in range(h - 1, -1, -1):
                ks, x = [], nxt[0][lv]
                while x:
                    ks.append(str(key[x]))
                    x = nxt[x][lv]
                out.append(f"L{lv + 1}: " + " ".join(ks))
            continue
        k = int(arg[0])
        upd, steps, y = walk(k)
        if op == "search":
            out.append(f"{'yes' if y else 'no'} {steps}")
        elif op == "insert" and not y:
            lvl = 1
            while lvl < MAXLEVEL and rand() >> 63:
                lvl += 1
            y = len(key)
            key.append(k)
            nxt.append([0] * lvl)
            for lv in range(lvl):
                nxt[y][lv] = nxt[upd[lv]][lv]
                nxt[upd[lv]][lv] = y
        elif op == "delete" and y:
            for lv in range(len(nxt[y])):
                nxt[upd[lv]][lv] = nxt[y][lv]
    sys.stdout.write("".join(s + "\n" for s in out))



main()
