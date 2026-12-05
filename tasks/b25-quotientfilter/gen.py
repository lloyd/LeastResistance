M64 = (1 << 64) - 1


def mix64(x):
    z = (x + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


class Filter:
    def __init__(self, qbits):
        self.n, self.count = 1 << qbits, 0
        self.occ, self.cont, self.shf, self.rem = [0] * self.n, [0] * self.n, [0] * self.n, [0] * self.n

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

    def lookup(self, x, r):
        if not self.occ[x]:
            return False
        p = self.run_start(x)
        while True:
            if self.rem[p] == r:
                return True
            p = (p + 1) % self.n
            if not self.cont[p]:
                return False

    def insert(self, x, r):
        n = self.n
        if not self.used(x):
            self.occ[x], self.rem[x], self.count = 1, r, self.count + 1
            return True
        had = self.occ[x]
        self.occ[x] = 1
        s = p = self.run_start(x)
        if had:
            while self.rem[p] < r:
                p = (p + 1) % n
                if not self.cont[p]:
                    break
            else:
                if self.rem[p] == r:
                    return False
        carry, i = (r, int(had and p != s), int(p != x)), p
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
        """Every (quotient, remainder) in ascending order, read in one pass from an empty slot."""
        e = next(i for i in range(self.n) if not self.used(i))
        pending, out = [], []
        for k in range(1, self.n + 1):
            i = (e + k) % self.n
            if self.occ[i]:
                pending.append(i)
            if self.used(i):
                if not self.cont[i]:
                    x = pending.pop(0)
                out.append((x, self.rem[i]))
        return sorted(out)

    def dump(self):
        return " ".join(f"{o}{c}{s}:{r}" if o or c or s else "."
                        for o, c, s, r in zip(self.occ, self.cont, self.shf, self.rem, strict=True))


class Pair:
    def __init__(self, qbits, rbits):
        self.qbits, self.rbits = qbits, rbits
        self.f = {"A": Filter(qbits), "B": Filter(qbits)}

    def split(self, key):
        f = mix64(int(key)) >> (64 - self.qbits - self.rbits)
        return f >> self.rbits, f & ((1 << self.rbits) - 1)

    def op(self, w):
        if w[0] == "insert":
            return "ok" if self.f[w[1]].insert(*self.split(w[2])) else "dup"
        if w[0] == "lookup":
            return "yes" if self.f[w[1]].lookup(*self.split(w[2])) else "no"
        if w[0] == "merge":
            d = self.f[w[1]]
            return str(sum(d.insert(x, r) for x, r in self.f[w[2]].fingerprints()))
        if w[0] == "count":
            return str(self.f[w[1]].count)
        return f"{w[1]}: {self.f[w[1]].dump()}"


def solve(inp: str) -> str:
    lines = inp.split("\n")
    qbits, rbits, q = map(int, lines[0].split())
    p = Pair(qbits, rbits)
    return "".join(p.op(line.split()) + "\n" for line in lines[1:1 + q])


def fmt(qbits, rbits, ops):
    return f"{qbits} {rbits} {len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(3, 4, ["insert A 1", "insert A 2", "insert A 3", "insert A 4", "dump A", "lookup A 2", "lookup A 5",
                   "count A"]),
        fmt(2, 1, ["insert A 1", "insert A 2", "insert A 1", "insert A 7", "lookup A 9", "dump A"]),
        fmt(3, 3, ["insert A 10", "insert A 11", "insert B 12", "insert B 13", "insert B 10", "merge A B", "dump A",
                   "dump B", "count A", "count B"]),
        fmt(4, 48, [f"insert A {k}" for k in range(1, 11)] + ["dump A", "lookup A 3", "lookup A 11"]),
        fmt(1, 2, ["insert B 5", "merge A B", "merge A B", "dump A", "lookup A 5", "lookup B 6", "count A"]),
    ]


def gen_case(rng, qbits, rbits, q, keys, load, merges, bias):
    p = Pair(qbits, rbits)
    sets = {"A": set(), "B": set()}
    cap = max(1, min((1 << qbits) - 1, int(load * (1 << qbits))))
    ops, dumped = [], 0
    while len(ops) < q:
        r = rng.random()
        f = "A" if rng.random() < bias else "B"
        k = rng.randrange(keys)
        if r < 0.5:
            fp = p.split(k)
            if fp not in sets[f] and len(sets[f]) >= cap:
                continue
            sets[f].add(fp)
            op = f"insert {f} {k}"
        elif r < 0.85:
            op = f"lookup {f} {k}"
        elif r < 0.9:
            d, s = rng.sample("AB", 2)
            if merges == 0 or len(sets[d] | sets[s]) > cap:
                continue
            merges -= 1
            sets[d] |= sets[s]
            op = f"merge {d} {s}"
        elif r < 0.95:
            op = f"count {f}"
        elif dumped + (1 << qbits) <= 300000 and (qbits <= 8 or rng.random() < 0.002):
            op = f"dump {f}"
            dumped += 1 << qbits
        else:
            continue
        ops.append(op)
    return fmt(qbits, rbits, ops)


def hidden(rng):
    cases = []
    for i in range(40):
        if i < 37:
            qbits = rng.choice([1, 2, 3, 4, 6, 8, 10])
            rbits = rng.choice([1, 2, 3, 8, 20, 40, 64 - qbits])
            q = rng.choice([10, 50, 300, 2000])
            keys = rng.choice([10, 100, 10 ** 6, 10 ** 18])
            load = rng.choice([0.5, 0.9, 1.0])
        else:
            qbits, rbits, q, keys, load = 15, rng.choice([8, 32]), 75000, 10 ** 18, 0.9
        cases.append(gen_case(rng, qbits, rbits, q, keys, load, q if i < 37 else 10, 0.5 if i < 37 else 0.8))
    return cases
