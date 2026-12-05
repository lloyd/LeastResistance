import sys

M64 = (1 << 64) - 1


class Filter:
    def __init__(self, n):
        self.n, self.count = n, 0
        self.occ, self.cont, self.shf, self.rem = [0] * n, [0] * n, [0] * n, [0] * n

    def used(self, i):
        return self.occ[i] or self.cont[i] or self.shf[i]

    def run_start(self, x):
        n, b = self.n, x
        while self.shf[b]:
            b = (b - 1) % n
        s = b
        while b != x:
            s = (s + 1) % n
            while self.cont[s]:
                s = (s + 1) % n
            b = (b + 1) % n
            while not self.occ[b]:
                b = (b + 1) % n
        return s

    def lookup(self, x, v):
        if not self.occ[x]:
            return False
        p = self.run_start(x)
        while self.rem[p] != v:
            p = (p + 1) % self.n
            if not self.cont[p]:
                return False
        return True

    def insert(self, x, v):
        n = self.n
        if not self.used(x):
            self.occ[x], self.rem[x], self.count = 1, v, self.count + 1
            return True
        had = self.occ[x]
        self.occ[x] = 1
        s = p = self.run_start(x)
        if had:
            while self.rem[p] < v:
                p = (p + 1) % n
                if not self.cont[p]:
                    break
            else:
                if self.rem[p] == v:
                    return False
        carry, i = (v, int(had and p != s), int(p != x)), p
        while True:
            empty = not self.used(i)
            old = (self.rem[i], self.cont[i], 1)
            self.rem[i], self.cont[i], self.shf[i] = carry
            if empty:
                break
            carry, i = old, (i + 1) % n
        if had and p == s:
            self.cont[(s + 1) % n] = 1
        self.count += 1
        return True

    def fingerprints(self):
        out = []
        for x in range(self.n):
            if self.occ[x]:
                p = self.run_start(x)
                out.append((x, self.rem[p]))
                p = (p + 1) % self.n
                while self.cont[p]:
                    out.append((x, self.rem[p]))
                    p = (p + 1) % self.n
        return out


lines = sys.stdin.read().split("\n")
qbits, rbits, ops = map(int, lines[0].split())
filters = {"A": Filter(1 << qbits), "B": Filter(1 << qbits)}
out = []
for line in lines[1:ops + 1]:
    op, f, arg = (line.split() + [""])[:3]
    flt = filters[f]
    if op in ("insert", "lookup"):
        h = (int(arg) + 0x9E3779B97F4A7C15) & M64
        h = ((h ^ (h >> 30)) * 0xBF58476D1CE4E5B9) & M64
        h = ((h ^ (h >> 27)) * 0x94D049BB133111EB) & M64
        fp = (h ^ (h >> 31)) >> (64 - qbits - rbits)
        x, v = fp >> rbits, fp & ((1 << rbits) - 1)
        if op == "insert":
            out.append("ok" if flt.insert(x, v) else "dup")
        else:
            out.append("yes" if flt.lookup(x, v) else "no")
    elif op == "merge":
        out.append(str(sum(flt.insert(x, v) for x, v in filters[arg].fingerprints())))
    elif op == "count":
        out.append(str(flt.count))
    else:
        cells = [f"{o}{c}{s}:{r}" if o or c or s else "."
                 for o, c, s, r in zip(flt.occ, flt.cont, flt.shf, flt.rem, strict=True)]
        out.append(f"{f}: " + " ".join(cells))
sys.stdout.write("".join(s + "\n" for s in out))
