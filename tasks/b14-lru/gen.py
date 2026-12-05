LIM = 9 * 10 ** 18


class Lru:
    """The oracle: a dict for lookup, a doubly linked list for recency."""

    def __init__(self, cap):
        self.cap, self.prev, self.next, self.val = cap, {None: None}, {None: None}, {}

    def unlink(self, k):
        p, n = self.prev.pop(k), self.next.pop(k)
        self.next[p], self.prev[n] = n, p

    def front(self, k):
        n = self.next[None]
        self.prev[k], self.next[k], self.next[None], self.prev[n] = None, n, k, k

    def shrink(self, out):
        while len(self.val) > self.cap:
            k = self.prev[None]
            self.unlink(k)
            out.append(f"evict {k} {self.val.pop(k)}")

    def op(self, words, out):
        cmd, k = words[0], int(words[1]) if len(words) > 1 else None
        if cmd == "put":
            if k in self.val:
                self.unlink(k)
            self.val[k] = int(words[2])
            self.front(k)
            self.shrink(out)
        elif cmd == "cap":
            self.cap = k
            self.shrink(out)
        elif cmd == "dump":
            items, k = [], self.next[None]
            while k is not None:
                items.append(f" {k}={self.val[k]}")
                k = self.next[k]
            out.append("cache:" + "".join(items))
        elif k not in self.val:
            out.append("miss")
        elif cmd == "del":
            self.unlink(k)
            del self.val[k]
            out.append("deleted")
        else:
            if cmd == "add":
                self.val[k] += int(words[2])
            if cmd != "peek":
                self.unlink(k)
                self.front(k)
            out.append(str(self.val[k]))


def solve(inp: str) -> str:
    lines = inp.split("\n")
    c, q = map(int, lines[0].split())
    lru, out = Lru(c), []
    for line in lines[1:1 + q]:
        lru.op(line.split(), out)
    return "".join(s + "\n" for s in out)


def fmt(c, ops):
    return f"{c} {len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(2, ["put 1 10", "put 2 20", "get 1", "put 3 30", "dump"]),
        fmt(0, ["put 5 1", "get 5", "dump", "del 5", "peek 5"]),
        fmt(3, ["put 9007199254740993 9007199254740993", "put 9007199254740992 1", "add 9007199254740993 2",
                "peek 9007199254740992", "dump", "cap 1", "dump"]),
        fmt(3, ["put 1 -5", "put 2 7", "put 3 0", "peek 1", "dump", "put 2 8", "put 4 4", "dump", "del 3",
                "add 1 1", "dump"]),
        fmt(2, ["add 1 1", "put 1 1", "put 1 2", "put 1 3", "dump", "cap 0", "dump", "cap 5", "put 7 7", "dump"]),
    ]


def gen_case(rng, q, keys, cap):
    base = rng.choice([0, 2 ** 53, 10 ** 18 - keys])
    lru, sink, ops, dumped = Lru(cap), [], [], 0
    big = rng.choice([10, 10 ** 9, 10 ** 18])
    while len(ops) < q - 1:
        r = rng.random()
        k = base + rng.randrange(keys)
        if r < 0.35:
            op = f"put {k} {rng.randint(-big, big)}"
        elif r < 0.55:
            op = f"get {k}"
        elif r < 0.62:
            op = f"peek {k}"
        elif r < 0.75:
            d = rng.randint(-big, big)
            if k in lru.val and abs(lru.val[k] + d) > LIM:
                d = -d
            op = f"add {k} {d}"
        elif r < 0.87:
            op = f"del {k}"
        elif r < 0.89:
            op = f"cap {rng.choice([0, 1, 2, max(1, cap // 2), cap, 2 * cap])}"
        elif len(lru.val) <= 50 or rng.random() < 0.002:
            if dumped + len(lru.val) > 200000:
                continue
            op = "dump"
            dumped += len(lru.val)
        else:
            continue
        lru.op(op.split(), sink)
        ops.append(op)
    return fmt(cap, ops + ["dump" if dumped + len(lru.val) <= 200000 else f"peek {base}"])


def hot_case(rng, cap, fill, keys, q=300000):
    """fill distinct puts, then q - fill operations, mostly on the least recently
    used entries, the rest on random keys from 1 to keys."""
    lru, sink = Lru(cap), []
    ops = [f"put {k} {rng.randint(-99, 99)}" for k in rng.sample(range(1, keys + 1), fill)]
    for op in ops:
        lru.op(op.split(), sink)
    while len(ops) < q - 1:
        r, k = rng.random(), rng.randint(1, keys)
        if rng.random() < 0.8:
            # Mostly the least recently used entries: the far end of the order.
            k = lru.prev[None]
            for _ in range(rng.randint(0, 100)):
                k = lru.prev[k]
        if r < 0.3:
            op = f"put {k} {rng.randint(-99, 99)}"
        elif r < 0.7:
            op = f"get {k}"
        elif r < 0.8:
            op = f"peek {k}"
        elif r < 0.95:
            op = f"add {k} {rng.randint(-99, 99)}"
        else:
            op = f"del {k}"
        lru.op(op.split(), sink)
        ops.append(op)
    return fmt(cap, ops + ["dump"])


def hidden(rng):
    cases = []
    for i in range(40):
        if i < 37:
            q = rng.choice([10, 50, 300, 2000])
            keys = rng.choice([3, 10, 100, 1000])
            cap = rng.choice([0, 1, 2, 5, 50, 500])
        else:
            q, keys, cap = 60000, rng.choice([20000, 300000]), rng.choice([1000, 100000])
        cases.append(gen_case(rng, q, keys, cap))
    # A cache of 150000 or more entries, hit mostly at its far end: finding or moving an entry
    # by walking the recency order cannot finish in time.
    for cap, fill, keys in [(200000, 170000, 180000), (200000, 160000, 160000), (150000, 150000, 199999),
                            (180000, 170000, 190000)]:
        cases.append(hot_case(rng, cap, fill, keys))
    return cases
