def solve(inp: str) -> str:
    data = inp.split("\n")
    n, q = map(int, data[0].split())
    log = max(1, (n - 1).bit_length())
    size = 1 << log
    sm = [0] * (2 * size)
    mn = [1 << 62] * (2 * size)
    ts = [False] * (2 * size)
    tv = [0] * (2 * size)
    for i, x in enumerate(map(int, data[1].split())):
        sm[size + i] = mn[size + i] = x

    def apply(k, s, v):
        ln = size >> (k.bit_length() - 1)
        if s:
            sm[k], mn[k], ts[k], tv[k] = v * ln, v, True, v
        else:
            sm[k] += v * ln
            mn[k] += v
            tv[k] += v

    def pull(k):
        sm[k], mn[k] = sm[2 * k] + sm[2 * k + 1], min(mn[2 * k], mn[2 * k + 1])

    def push(k):
        if ts[k] or tv[k]:
            apply(2 * k, ts[k], tv[k])
            apply(2 * k + 1, ts[k], tv[k])
            ts[k], tv[k] = False, 0

    for k in range(size - 1, 0, -1):
        pull(k)
    out = []
    for line in data[2:2 + q]:
        op, a, b, *v = line.split()
        l, r = int(a) + size, int(b) + 1 + size
        for i in range(log, 0, -1):
            if (l >> i) << i != l:
                push(l >> i)
            if (r >> i) << i != r:
                push((r - 1) >> i)
        if op in ("add", "set"):
            l0, r0 = l, r
            while l < r:
                if l & 1:
                    apply(l, op == "set", int(v[0]))
                    l += 1
                if r & 1:
                    r -= 1
                    apply(r, op == "set", int(v[0]))
                l >>= 1
                r >>= 1
            for i in range(1, log + 1):
                if (l0 >> i) << i != l0:
                    pull(l0 >> i)
                if (r0 >> i) << i != r0:
                    pull((r0 - 1) >> i)
        else:
            s, m = 0, 1 << 62
            while l < r:
                if l & 1:
                    s, m, l = s + sm[l], min(m, mn[l]), l + 1
                if r & 1:
                    r -= 1
                    s, m = s + sm[r], min(m, mn[r])
                l >>= 1
                r >>= 1
            out.append(str(s if op == "sum" else m))
    return "".join(x + "\n" for x in out)


def fmt(a, ops):
    return f"{len(a)} {len(ops)}\n{' '.join(map(str, a))}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt([1, 2, 3, 4, 5], ["sum 0 4", "min 1 3", "add 1 3 10", "sum 0 4", "min 0 4", "set 2 4 -1",
                              "sum 0 4", "min 1 2"]),
        fmt([5], ["sum 0 0", "add 0 0 -7", "min 0 0", "set 0 0 3", "add 0 0 1", "sum 0 0"]),
        fmt([0, 0, 0, 0, 0, 0, 0], ["set 0 6 4", "add 2 5 -1", "set 3 3 9", "add 0 6 2", "sum 0 6", "min 0 6",
                                    "sum 3 4", "min 4 6"]),
        fmt([10 ** 12, -10 ** 12, 999999999999, 7], ["sum 0 3", "add 0 3 1000000", "min 0 3", "sum 0 1",
                                                      "set 1 2 1000000000000", "sum 0 3", "min 1 3"]),
        fmt([-3, 8, -1, 0, 6, 2], ["add 0 5 1", "set 1 4 2", "add 3 5 -5", "min 0 5", "sum 0 5", "sum 2 2",
                                   "set 0 5 0", "sum 0 5", "min 5 5"]),
    ]


def hidden(rng):
    T, M = 10 ** 12, 10 ** 6
    cases = []
    for i in range(40):
        big = i >= 37
        n = 50000 if big else rng.choice([1, 2, 5, 30, 1000, 10000])
        q = 50000 if big else rng.choice([5, 50, 1000, 5000])
        kind = rng.choice(["small", "wide", "positive"])
        lim = 10 if kind == "small" else T

        def val():
            return rng.randint(0 if kind == "positive" else -lim, lim)

        def rng_range():
            r = rng.random()
            if r < 0.1:
                return 0, n - 1
            if r < 0.2:
                x = rng.randrange(n)
                return x, x
            a, b = rng.randrange(n), rng.randrange(n)
            return min(a, b), max(a, b)

        a = [val() for _ in range(n)]
        ops = []
        for _ in range(q):
            l, r = rng_range()
            op = rng.choice(["add", "add", "set", "sum", "sum", "min", "min"])
            if op == "add":
                ops.append(f"add {l} {r} {rng.randint(-min(lim, M), min(lim, M))}")
            elif op == "set":
                ops.append(f"set {l} {r} {val()}")
            else:
                ops.append(f"{op} {l} {r}")
        if not any(op.startswith(("sum", "min")) for op in ops):
            ops.append(f"sum 0 {n - 1}")
        cases.append(fmt(a, ops))
    return cases
