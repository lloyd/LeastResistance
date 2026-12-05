M64 = (1 << 64) - 1
EMPTY, TOMB = None, ()


def mix64(x):
    z = (x + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


class Table:
    def __init__(self):
        self.m, self.live, self.tomb = 8, 0, 0
        self.slots = [EMPTY] * 8

    def probe(self, k):
        i, j = mix64(k & M64) & (self.m - 1), 0
        while True:
            yield i
            j += 1
            i = (i + j) & (self.m - 1)

    def place(self, k, v):
        for i in self.probe(k):
            if self.slots[i] is EMPTY:
                self.slots[i] = (k, v)
                return

    def op(self, w, out):
        if w[0] == "dump":
            cells = ["." if s is EMPTY else "#" if s is TOMB else f"{s[0]}={s[1]}" for s in self.slots]
            out.append(f"size {self.m} live {self.live} tomb {self.tomb}: " + " ".join(cells))
            return
        k, first_tomb = int(w[1]), None
        for i in self.probe(k):
            s = self.slots[i]
            if s is EMPTY or (s is not TOMB and s[0] == k):
                break
            if s is TOMB and first_tomb is None:
                first_tomb = i
        found = s is not EMPTY
        if w[0] == "get":
            out.append(str(s[1]) if found else "missing")
        elif w[0] == "del":
            if found:
                self.slots[i] = TOMB
                self.live, self.tomb = self.live - 1, self.tomb + 1
            out.append("deleted" if found else "missing")
        elif found:
            self.slots[i] = (k, int(w[2]))
            out.append("updated")
        else:
            v = int(w[2])
            if 4 * (self.live + self.tomb + 1) > 3 * self.m:
                old, self.m, self.tomb = self.slots, 8, 0
                while 2 * (self.live + 1) > self.m:
                    self.m *= 2
                self.slots = [EMPTY] * self.m
                for s in old:
                    if s is not EMPTY and s is not TOMB:
                        self.place(*s)
                self.place(k, v)
            elif first_tomb is not None:
                self.slots[first_tomb] = (k, v)
                self.tomb -= 1
            else:
                self.slots[i] = (k, v)
            self.live += 1
            out.append("inserted")


def solve(inp: str) -> str:
    lines = inp.split("\n")
    t, out = Table(), []
    for line in lines[1:1 + int(lines[0])]:
        t.op(line.split(), out)
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(["put 1 100", "put 2 200", "get 1", "get 3", "del 2", "dump"]),
        fmt(["put 5 1", "put 5 2", "get 5", "del 5", "del 5", "get 5", "dump"]),
        fmt([f"put {k} {k * 10}" for k in range(1, 8)] + ["dump", "del 3", "del 4", "put 3 33", "dump"]),
        fmt(["put -1 -1", "put 9223372036854775807 1", "put -9223372036854775808 2", "get -1",
             "get 9223372036854775807", "dump"]),
        fmt([f"put {k} {k}" for k in range(10, 16)] + [f"del {k}" for k in range(10, 15)] +
            ["dump", "put 1 1", "put 2 2", "dump", "get 15"]),
    ]


def hidden(rng):
    cases = []
    for i in range(40):
        q = rng.choice([10, 50, 200, 2000]) if i < 37 else 100000
        keys = rng.choice([4, 16, 100, 1000, 10 ** 6])
        base = rng.choice([0, -keys // 2, 2 ** 53, -2 ** 63, 2 ** 63 - keys])
        pput = rng.choice([0.3, 0.5, 0.7])
        big = rng.choice([1000, 10 ** 18])
        t, sink, ops, dumped = Table(), [], [], 0
        while len(ops) < q - 1:
            r = rng.random()
            k = base + rng.randrange(keys)
            if r < pput:
                op = f"put {k} {rng.randint(-big, big)}"
            elif r < pput + 0.15:
                op = f"get {k}"
            elif r < 0.97:
                op = f"del {k}"
            elif dumped + t.m <= 150000 and (t.m <= 256 or rng.random() < 0.01):
                op = "dump"
                dumped += t.m
            else:
                continue
            t.op(op.split(), sink)
            ops.append(op)
        cases.append(fmt(ops + ["dump" if dumped + t.m <= 200000 else f"get {base}"]))
    return cases
