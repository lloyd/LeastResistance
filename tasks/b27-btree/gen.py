from bisect import bisect_left


def solve(inp: str) -> str:
    lines = inp.split("\n")
    t, q = map(int, lines[0].split())
    root = [[], []]
    out = []

    def find(k):
        x = root
        while True:
            i = bisect_left(x[0], k)
            if i < len(x[0]) and x[0][i] == k:
                return True
            if not x[1]:
                return False
            x = x[1][i]

    def split(x, i):
        c = x[1][i]
        right = [c[0][t:], c[1][t:]]
        x[0].insert(i, c[0][t - 1])
        x[1].insert(i + 1, right)
        del c[0][t - 1:], c[1][t:]

    def insert(k):
        nonlocal root
        if len(root[0]) == 2 * t - 1:
            root = [[], [root]]
            split(root, 0)
        x = root
        while x[1]:
            i = bisect_left(x[0], k)
            if len(x[1][i][0]) == 2 * t - 1:
                split(x, i)
                if k > x[0][i]:
                    i += 1
            x = x[1][i]
        x[0].insert(bisect_left(x[0], k), k)

    def merge(x, i):
        a, b = x[1][i], x[1][i + 1]
        a[0] += [x[0].pop(i)] + b[0]
        a[1] += b[1]
        del x[1][i + 1]
        return a

    def delete(k):
        nonlocal root
        x = root
        while True:
            i = bisect_left(x[0], k)
            if i < len(x[0]) and x[0][i] == k:
                if not x[1]:
                    del x[0][i]
                    return
                y, z = x[1][i], x[1][i + 1]
                if len(y[0]) >= t:
                    w = y
                    while w[1]:
                        w = w[1][-1]
                    k = x[0][i] = w[0][-1]
                    x = y
                elif len(z[0]) >= t:
                    w = z
                    while w[1]:
                        w = w[1][0]
                    k = x[0][i] = w[0][0]
                    x = z
                else:
                    x = merge(x, i)
            else:
                c = x[1][i]
                if len(c[0]) == t - 1:
                    if i > 0 and len(x[1][i - 1][0]) >= t:
                        s = x[1][i - 1]
                        c[0].insert(0, x[0][i - 1])
                        x[0][i - 1] = s[0].pop()
                        if s[1]:
                            c[1].insert(0, s[1].pop())
                    elif i < len(x[0]) and len(x[1][i + 1][0]) >= t:
                        s = x[1][i + 1]
                        c[0].append(x[0][i])
                        x[0][i] = s[0].pop(0)
                        if s[1]:
                            c[1].append(s[1].pop(0))
                    elif i < len(x[0]):
                        c = merge(x, i)
                    else:
                        c = merge(x, i - 1)
                x = c
            if not root[0] and root[1]:
                root = root[1][0]

    for line in lines[1:1 + q]:
        op, *arg = line.split()
        if op == "dump":
            parts, st = [], [root]
            while st:
                x = st.pop()
                parts.append("[" + " ".join(map(str, x[0])) + "]")
                st += reversed(x[1])
            out.append(" ".join(parts))
            continue
        k = int(arg[0])
        if op == "find":
            out.append("yes" if find(k) else "no")
        elif op == "insert" and not find(k):
            insert(k)
        elif op == "delete" and find(k):
            delete(k)
    return "".join(s + "\n" for s in out)


def fmt(t, ops):
    return f"{t} {len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(2, [f"insert {k}" for k in range(1, 11)] + ["dump", "delete 4", "dump", "delete 6", "dump", "find 6",
                                                         "find 7"]),
        fmt(3, [f"insert {k}" for k in (5, 1, 9, 3, 7, 2, 8, 4, 6, 10, 11, 12)]
            + ["dump", "insert 5", "delete 13", "dump", "delete 9", "dump", "delete 3", "dump"]),
        fmt(2, [f"insert {k}" for k in (50, 40, 30, 20, 10, 60, 70, 80, 90)]
            + ["dump", "delete 50", "dump", "delete 20", "dump", "delete 10", "dump", "delete 80", "dump"]),
        fmt(3, ["dump", "find 1", "delete 1", "insert -1", "dump", "delete -1", "dump"]),
        fmt(2, [f"insert {k}" for k in (8, -3, 15, 0, 22, -10, 4, 9, 1, 30, -7, 12, 5)]
            + ["dump"] + [x for k in (15, 0, 8, -10, 22, 4) for x in (f"delete {k}", "dump")]),
    ]


def script(rng, q, lim, mode, budget):
    ops, keys, pins, dumped = [], [], {}, 0
    while len(ops) < q - 1:
        r = rng.random()
        if mode == "fill" and len(ops) < q // 2:
            r = 0
        if r < 0.45:
            k = rng.randint(-lim, lim) if mode != "fill" else len(ops) * rng.choice([1, -1, 1])
            if k not in pins:
                pins[k] = len(keys)
                keys.append(k)
            ops.append(f"insert {k}")
        elif r < 0.8:
            if keys and rng.random() < 0.85:
                j = rng.randrange(len(keys))
                k = keys[j]
                keys[j] = keys[-1]
                pins[keys[j]] = j
                keys.pop()
                del pins[k]
            else:
                k = rng.randint(-lim, lim)
                if k in pins:
                    continue
            ops.append(f"delete {k}")
        elif r < 0.9:
            ops.append(f"find {rng.choice(keys) if keys and rng.random() < 0.5 else rng.randint(-lim, lim)}")
        elif dumped + len(keys) <= budget and (len(keys) <= 1000 or rng.random() < 0.002):
            ops.append("dump")
            dumped += len(keys)
    return ops + ["dump"] if dumped + len(keys) <= budget else ops + ["find 0"]


def hidden(rng):
    B = 10 ** 9
    cases = []
    for i in range(44):
        t = rng.choice([2, 2, 3, 4, 5, 10])
        if i < 40:
            q = rng.choice([5, 10, 30, 100, 300, 1000, 5000])
            lim = rng.choice([5, 20, 100, B])
            mode = "fill" if rng.random() < 0.15 else "rand"
        else:
            q, lim, mode = 120000, B, "fill" if i % 2 else "rand"
        cases.append(fmt(t, script(rng, q, lim, mode, 200000)))
    return cases
