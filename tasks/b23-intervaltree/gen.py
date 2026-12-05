LO, HI, MX, H, L, R = range(6)


def h(n):
    return n[H] if n else 0


def fix(n):
    n[H] = 1 + max(h(n[L]), h(n[R]))
    n[MX] = max(n[HI], n[L][MX] if n[L] else n[HI], n[R][MX] if n[R] else n[HI])


def rot_right(n):
    x = n[L]
    n[L], x[R] = x[R], n
    fix(n)
    fix(x)
    return x


def rot_left(n):
    x = n[R]
    n[R], x[L] = x[L], n
    fix(n)
    fix(x)
    return x


def balance(n):
    fix(n)
    b = h(n[L]) - h(n[R])
    if b > 1:
        if h(n[L][L]) < h(n[L][R]):
            n[L] = rot_left(n[L])
        return rot_right(n)
    if b < -1:
        if h(n[R][R]) < h(n[R][L]):
            n[R] = rot_right(n[R])
        return rot_left(n)
    return n


def insert(n, k):
    if n is None:
        return [k[0], k[1], k[1], 1, None, None]
    if k < (n[LO], n[HI]):
        n[L] = insert(n[L], k)
    else:
        n[R] = insert(n[R], k)
    return balance(n)


def delete(n, k):
    nk = (n[LO], n[HI])
    if k < nk:
        n[L] = delete(n[L], k)
    elif k > nk:
        n[R] = delete(n[R], k)
    else:
        if n[L] is None:
            return n[R]
        if n[R] is None:
            return n[L]
        s = n[R]
        while s[L]:
            s = s[L]
        n[LO], n[HI] = s[LO], s[HI]
        n[R] = delete(n[R], (s[LO], s[HI]))
    return balance(n)


def contains(n, k):
    while n:
        nk = (n[LO], n[HI])
        if k == nk:
            return True
        n = n[L] if k < nk else n[R]
    return False


def query(n, a, b, out):
    if n is None or n[MX] < a:
        return
    query(n[L], a, b, out)
    if n[LO] > b:
        return
    if n[HI] >= a:
        out.append(f"{n[LO]},{n[HI]}")
    query(n[R], a, b, out)


def pre(n, out):
    if n:
        out.append(f"{n[LO]},{n[HI]},{n[MX]}")
        pre(n[L], out)
        pre(n[R], out)
    return out


def solve(inp: str) -> str:
    lines = inp.split("\n")
    root, size, out = None, 0, []
    for line in lines[1:1 + int(lines[0])]:
        op = line.split()
        if op[0] in ("insert", "delete"):
            k = (int(op[1]), int(op[2]))
            has = contains(root, k)
            if op[0] == "insert" and not has:
                root, size = insert(root, k), size + 1
            elif op[0] == "delete" and has:
                root, size = delete(root, k), size - 1
            out.append(("added" if not has else "exists") if op[0] == "insert" else
                       ("deleted" if has else "missing"))
        elif op[0] in ("stab", "overlap"):
            a = int(op[1])
            b = int(op[2]) if op[0] == "overlap" else a
            res = []
            query(root, a, b, res)
            out.append(" ".join(res) if res else "none")
        elif op[0] == "size":
            out.append(str(size))
        else:
            out.append(" ".join(pre(root, ["tree:"])))
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(["insert 5 10", "insert 1 3", "insert 12 15", "stab 2", "stab 11", "overlap 3 12", "dump"]),
        fmt(["insert 1 1", "insert 2 2", "insert 3 3", "dump", "insert 4 4", "insert 5 5", "dump", "delete 2 2",
             "dump", "delete 2 2", "size"]),
        fmt(["stab 0", "insert 0 100", "insert 0 100", "insert 0 5", "insert -5 0", "stab 0", "overlap -10 -6",
             "delete 0 100", "dump", "size"]),
        fmt(["insert 10 20", "insert 5 30", "insert 15 16", "insert 1 2", "insert 25 40", "insert 3 4",
             "dump", "delete 10 20", "dump", "overlap 4 15", "stab 30", "delete 5 30", "dump"]),
        fmt(["insert -1000000000 1000000000", "insert 7 7", "insert 6 9", "insert 8 8", "stab 7",
             "overlap 9 1000000000", "delete 7 7", "delete 6 9", "dump", "stab -1000000000"]),
    ]


def hidden(rng):
    B = 10 ** 9
    cases = []
    for i in range(42):
        big = i >= 39
        q = 80000 if big else rng.choice([10, 30, 200, 2000])
        span = rng.choice([10, 1000, B]) if not big else 10 ** 6
        width = rng.choice([0, 3, span // 10 or 1, span]) if not big else rng.choice([100, 1000])
        ins = rng.choice([0.4, 0.55, 0.7])
        live, ops, matches, dumped = [], [], 0, 0

        def interval():
            lo = rng.randint(-span, span)
            return lo, min(lo + rng.randint(0, width), B)

        while len(ops) < q:
            r = rng.random()
            if r < ins:
                k = rng.choice(live) if live and rng.random() < 0.05 else interval()
                ops.append(f"insert {k[0]} {k[1]}")
                live.append(k)
            elif r < ins + 0.2:
                if live and rng.random() < 0.85:
                    j = rng.randrange(len(live))
                    live[j], live[-1] = live[-1], live[j]
                    k = live.pop()
                else:
                    k = interval()
                ops.append(f"delete {k[0]} {k[1]}")
            elif r < ins + 0.35:
                a = rng.randint(-span, span)
                b = a if rng.random() < 0.5 else min(a + rng.randint(0, width), B)
                if not big:
                    m = sum(1 for lo, hi in live if lo <= b and hi >= a)
                    if matches + m > 200000:
                        continue
                    matches += m
                ops.append(f"stab {a}" if a == b and rng.random() < 0.8 else f"overlap {a} {b}")
            elif r < ins + 0.4:
                ops.append("size")
            elif dumped + len(live) <= 50000 and (len(live) <= 300 or rng.random() < 0.001):
                ops.append("dump")
                dumped += len(live)
        cases.append(fmt(ops))
    return cases
