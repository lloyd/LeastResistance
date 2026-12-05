M64 = (1 << 64) - 1
GOLDEN = 0x9E3779B97F4A7C15


def mix64(x):
    z = (x + GOLDEN) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


def solve(inp: str) -> str:
    lines = inp.split("\n")
    d, w, seed, mode, q = lines[0].split()
    d, w, seed = int(d), int(w), int(seed)
    seeds = [mix64((seed + j * GOLDEN) & M64) for j in range(d)]
    rows, out = [[0] * w for _ in range(d)], []
    for line in lines[1:1 + int(q)]:
        op = line.split()
        if op[0] == "dump":
            out += [" ".join(map(str, r)) for r in rows]
            continue
        x = int(op[1])
        cols = [mix64(x ^ s) % w for s in seeds]
        est = min(r[c] for r, c in zip(rows, cols, strict=True))
        if op[0] == "est":
            out.append(str(est))
        elif mode == "plain":
            for r, c in zip(rows, cols, strict=True):
                r[c] += int(op[2])
        else:
            for r, c in zip(rows, cols, strict=True):
                r[c] = max(r[c], est + int(op[2]))
    return "".join(s + "\n" for s in out)


def fmt(d, w, seed, mode, ops):
    return f"{d} {w} {seed} {mode} {len(ops)}\n" + "".join(op + "\n" for op in ops)


EX = ["add 1 3", "add 2 4", "add 3 1", "add 4 2", "est 1", "est 2", "est 3", "est 4", "est 5", "dump"]


def public():
    return [
        fmt(2, 3, 0, "plain", EX),
        fmt(2, 3, 0, "conservative", EX),
        fmt(3, 1, 18446744073709551615, "plain", ["add 0 1000000000000", "add 7 9007199254740993", "est 5", "dump"]),
        fmt(4, 7, 9223372036854775808, "conservative",
            ["add 10 1", "add 11 2", "add 12 3", "add 10 4", "est 10", "est 11", "est 12", "est 13", "dump"]),
        fmt(1, 3, 0, "plain", ["est 1", "add 1000000000000000000 5", "est 1000000000000000000", "dump"]),
    ]


def hidden(rng):
    cases = []
    for i in range(40):
        if i < 37:
            q = rng.choice([10, 100, 1000, 5000])
            d, w = rng.randint(1, 8), rng.choice([1, 2, 3, 10, 97, 1000, 20000])
        else:
            q, d, w = 60000, rng.choice([4, 5]), rng.choice([1009, 40000])
        mode = rng.choice(["plain", "conservative"])
        seed = rng.choice([0, rng.randrange(1 << 64), (1 << 64) - 1 - rng.randrange(10)])
        keys = rng.choice([5, 100, 10000, 10 ** 18])
        cmax = rng.choice([1, 100, 10 ** 13]) if q <= 5000 else rng.choice([100, 10 ** 13])
        ops, dumped = [], 0
        while len(ops) < q - 1:
            r = rng.random()
            x = rng.randrange(keys) if rng.random() < 0.9 else rng.randrange(10 ** 18 + 1)
            if r < 0.6:
                ops.append(f"add {x} {rng.randint(1, cmax)}")
            elif r < 0.97:
                ops.append(f"est {x}")
            elif dumped + d * w <= 200000 and (d * w <= 2000 or rng.random() < 0.002):
                ops.append("dump")
                dumped += d * w
        cases.append(fmt(d, w, seed, mode, ops + [f"est {rng.randrange(keys)}"]))
    return cases
