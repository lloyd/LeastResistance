M64 = (1 << 64) - 1
MAXLEVEL = 8


def solve(inp: str) -> str:
    lines = inp.split("\n")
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
    return "".join(s + "\n" for s in out)


def fmt(seed, ops):
    return f"{seed} {len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(1, [f"insert {k}" for k in (30, 10, 50, 20, 40)] + ["dump", "search 40", "search 35", "search 5"]),
        fmt(42, ["dump", "search 7", "insert 7", "insert 7", "dump", "delete 7", "delete 7", "dump", "insert 9",
                 "dump"]),
        fmt(2024, [f"insert {k}" for k in range(1, 13)] + ["dump", "delete 6", "delete 1", "dump", "search 12",
                                                           "search 6"]),
        fmt(9223372036854775807, [f"insert {k}" for k in (-3, 8, -1, 0, 5, 2)] + ["dump", "search 100", "delete 0",
                                                                                   "dump"]),
        fmt(0, [f"insert {k * 7 % 20}" for k in range(20)] + ["dump"]
            + [f"search {k}" for k in (-1, 0, 10, 19, 20)]),
    ]


def script(rng, q, lim, budget):
    ops, keys, pins, dumped = [], [], {}, 0
    while len(ops) < q - 1:
        r = rng.random()
        if r < 0.45:
            k = rng.randint(-lim, lim)
            if k not in pins:
                pins[k] = len(keys)
                keys.append(k)
            ops.append(f"insert {k}")
        elif r < 0.7:
            if keys and rng.random() < 0.8:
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
        elif r < 0.95:
            ops.append(f"search {rng.choice(keys) if keys and rng.random() < 0.5 else rng.randint(-lim, lim)}")
        elif dumped + 2 * len(keys) <= budget and (len(keys) <= 1000 or rng.random() < 0.002):
            ops.append("dump")
            dumped += 2 * len(keys)
    return ops + ["dump"] if dumped + 2 * len(keys) <= budget else ops + ["search 0"]


def hidden(rng):
    B = 10 ** 9
    cases = []
    for i in range(44):
        seed = rng.choice([rng.randrange(1 << 20), rng.randrange(1 << 53, 1 << 63), rng.randrange(1 << 63)])
        if i < 40:
            q = rng.choice([5, 10, 30, 100, 300, 1000, 5000])
            cases.append(fmt(seed, script(rng, q, rng.choice([5, 20, 100, B]), 260000)))
        else:
            cases.append(fmt(seed, script(rng, 120000, B, 260000)))
    return cases
