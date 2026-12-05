def solve(inp: str) -> str:
    key, col, L, R, P, S = [0], [0], [0], [0], [0], [0]
    C = (L, R)
    root = 0
    out = []

    def rot(x, d):
        nonlocal root
        a, b = C[1 - d], C[d]
        y = a[x]
        m = b[y]
        a[x] = m
        if m:
            P[m] = x
        p = P[x]
        P[y] = p
        if p == 0:
            root = y
        elif L[p] == x:
            L[p] = y
        else:
            R[p] = y
        b[y] = x
        P[x] = y
        S[y] = S[x]
        S[x] = S[L[x]] + S[R[x]] + 1

    def find(k):
        n = root
        while n and key[n] != k:
            n = L[n] if k < key[n] else R[n]
        return n

    def transplant(u, v):
        nonlocal root
        p = P[u]
        if p == 0:
            root = v
        elif L[p] == u:
            L[p] = v
        else:
            R[p] = v
        P[v] = p

    def insert(k):
        nonlocal root
        if find(k):
            return
        z = len(key)
        key.append(k)
        col.append(1)
        L.append(0)
        R.append(0)
        S.append(1)
        p, n = 0, root
        while n:
            S[n] += 1
            p = n
            n = L[n] if k < key[n] else R[n]
        P.append(p)
        if p == 0:
            root = z
        elif k < key[p]:
            L[p] = z
        else:
            R[p] = z
        while col[P[z]]:
            p = P[z]
            g = P[p]
            d = 0 if L[g] == p else 1
            y = C[1 - d][g]
            if col[y]:
                col[p] = col[y] = 0
                col[g] = 1
                z = g
            else:
                if z == C[1 - d][p]:
                    z = p
                    rot(z, d)
                col[P[z]] = 0
                col[P[P[z]]] = 1
                rot(P[P[z]], 1 - d)
        col[root] = 0

    def delete(k):
        z = find(k)
        if not z:
            return
        y = z
        if L[z] and R[z]:
            y = R[z]
            while L[y]:
                y = L[y]
        n = P[y]
        while n:
            S[n] -= 1
            n = P[n]
        orig = col[y]
        if not L[z]:
            x = R[z]
            transplant(z, x)
        elif not R[z]:
            x = L[z]
            transplant(z, x)
        else:
            x = R[y]
            if P[y] == z:
                P[x] = y
            else:
                transplant(y, x)
                R[y] = R[z]
                P[R[y]] = y
            transplant(z, y)
            L[y] = L[z]
            P[L[y]] = y
            col[y] = col[z]
            S[y] = S[z]
        if orig:
            return
        while x != root and not col[x]:
            p = P[x]
            d = 0 if x == L[p] else 1
            w = C[1 - d][p]
            if col[w]:
                col[w] = 0
                col[p] = 1
                rot(p, d)
                w = C[1 - d][p]
            if not col[L[w]] and not col[R[w]]:
                col[w] = 1
                x = p
            else:
                if not col[C[1 - d][w]]:
                    col[C[d][w]] = 0
                    col[w] = 1
                    rot(w, 1 - d)
                    w = C[1 - d][p]
                col[w] = col[p]
                col[p] = 0
                col[C[1 - d][w]] = 0
                rot(p, d)
                x = root
        col[x] = 0

    lines = inp.split("\n")
    for line in lines[1:1 + int(lines[0])]:
        op, *arg = line.split()
        v = int(arg[0]) if arg else 0
        if op == "insert":
            insert(v)
        elif op == "delete":
            delete(v)
        elif op == "rank":
            r, n = 0, root
            while n:
                if key[n] < v:
                    r += S[L[n]] + 1
                    n = R[n]
                else:
                    n = L[n]
            out.append(str(r))
        elif op == "select":
            if v > S[root]:
                out.append("none")
                continue
            n = root
            while v != S[L[n]] + 1:
                if v <= S[L[n]]:
                    n = L[n]
                else:
                    v -= S[L[n]] + 1
                    n = R[n]
            out.append(str(key[n]))
        else:
            parts, st = [], [root] if root else []
            while st:
                n = st.pop()
                parts.append(f"{key[n]}{'R' if col[n] else 'B'}")
                if R[n]:
                    st.append(R[n])
                if L[n]:
                    st.append(L[n])
            out.append(" ".join(["tree:", *parts]))
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(["insert 10", "insert 20", "insert 30", "dump", "insert 15", "insert 25", "dump", "rank 20", "select 2"]),
        fmt(["insert 5", "insert 5", "delete 7", "dump", "delete 5", "dump", "select 1", "rank 100"]),
        fmt([f"insert {k}" for k in range(1, 11)] + ["dump", "delete 4", "dump", "delete 8", "dump", "delete 1",
                                                       "dump", "select 5", "rank 6"]),
        fmt([f"insert {k}" for k in (41, 38, 31, 12, 19, 8)] + ["dump"]
            + [x for k in (8, 12, 19, 31, 38, 41) for x in (f"delete {k}", "dump")]),
        fmt([f"insert {k}" for k in (-5, 3, -9, 0, 7, -2, 11, 4, -7)]
            + ["dump", "rank -3", "rank 0", "rank 1000", "select 1", "select 9", "select 10", "delete 3", "dump"]),
    ]


def script(rng, q, lim, mode, budget):
    ops, keys, dumped = [], [], 0
    pins = {}
    while len(ops) < q - 1:
        r = rng.random()
        if mode == "asc" and len(ops) < q // 2:
            ops.append(f"insert {len(ops) - lim}")
            pins[len(ops) - 1 - lim] = len(keys)
            keys.append(len(ops) - 1 - lim)
            continue
        if r < 0.45:
            k = rng.randint(-lim, lim)
            if k not in pins:
                pins[k] = len(keys)
                keys.append(k)
            ops.append(f"insert {k}")
        elif r < 0.75:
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
        elif r < 0.85:
            ops.append(f"rank {rng.randint(-lim - 1, lim + 1)}")
        elif r < 0.95:
            ops.append(f"select {rng.randint(1, len(keys) + 2)}")
        elif dumped + len(keys) <= budget and (len(keys) <= 2000 or rng.random() < 0.002):
            ops.append("dump")
            dumped += len(keys)
    return ops + ["dump"] if dumped + len(keys) <= budget else ops + ["select 1"]


def rank_heavy(rng, n, q, churn):
    """n random inserts, then rank and select near the top of the tree, with a
    share churn of deletes and inserts among them."""
    B = 10 ** 9
    keys = rng.sample(range(-B, B + 1), n)
    ops = [f"insert {k}" for k in keys]
    keys.sort()
    while len(ops) < q - 1:
        r = rng.random()
        if r < churn:
            k = rng.randint(-B, B)
            ops.append(f"{rng.choice(['insert', 'delete'])} {k if rng.random() < 0.5 else rng.choice(keys)}")
        elif r < 0.5 + churn / 2:
            ops.append(f"rank {keys[rng.randrange(len(keys) * 4 // 5, len(keys))] + rng.randint(-1, 1)}")
        else:
            ops.append(f"select {rng.randint(len(keys) * 4 // 5, len(keys) + 1)}")
    return ops + ["dump"]


def hidden(rng):
    B = 10 ** 9
    cases = []
    for i in range(40):
        if i < 36:
            q = rng.choice([5, 10, 30, 100, 300, 1000, 5000])
            lim = rng.choice([5, 20, 100, B])
            mode = "asc" if rng.random() < 0.15 else "rand"
            cases.append(fmt(script(rng, q, lim, mode, 200000)))
        else:
            mode = "asc" if i % 2 else "rand"
            cases.append(fmt(script(rng, 120000, B if mode == "rand" else 70000, mode, 200000)))
    # A large tree asked for high ranks: counting keys by walking the tree in
    # order cannot finish in time.
    for n, churn in [(60000, 0.0), (60000, 0.1), (50000, 0.2), (70000, 0.05)]:
        cases.append(fmt(rank_heavy(rng, n, 120000, churn)))
    return cases
