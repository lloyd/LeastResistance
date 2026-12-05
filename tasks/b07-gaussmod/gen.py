BIG = 10 ** 18


def rref(p, rows, m):
    """Reduced row echelon form of the augmented rows; returns pivot columns."""
    piv, r = [], 0
    for col in range(m + 1):
        k = next((i for i in range(r, len(rows)) if rows[i][col]), None)
        if k is None:
            continue
        rows[r], rows[k] = rows[k], rows[r]
        inv = pow(rows[r][col], p - 2, p)
        rows[r] = [v * inv % p for v in rows[r]]
        pr = rows[r]
        for i in range(len(rows)):
            f = rows[i][col]
            if i != r and f:
                rows[i] = [(v - f * w) % p for v, w in zip(rows[i], pr)]
        piv.append(col)
        r += 1
    return piv


def solve(inp: str) -> str:
    tok = inp.split()
    p, n, m = int(tok[0]), int(tok[1]), int(tok[2])
    vals = [int(t) % p for t in tok[3:3 + n * (m + 1)]]
    rows = [vals[i * (m + 1):(i + 1) * (m + 1)] for i in range(n)]
    piv = rref(p, rows, m)
    if piv and piv[-1] == m:
        return f"rank {len(piv) - 1}\nnone\n"
    out = [f"rank {len(piv)}", "unique" if len(piv) == m else "many"]
    x = [0] * m
    for i, c in enumerate(piv):
        x[c] = rows[i][m]
    out.append(" ".join(map(str, x)))
    for f in sorted(set(range(m)) - set(piv)):
        v = [0] * m
        v[f] = 1
        for i, c in enumerate(piv):
            v[c] = -rows[i][f] % p
        out.append(" ".join(map(str, v)))
    return "\n".join(out) + "\n"


def fmt(p, a, b):
    return f"{p} {len(a)} {len(a[0])}\n" + "".join(" ".join(map(str, r + [y])) + "\n" for r, y in zip(a, b))


def public():
    return [
        fmt(7, [[1, 2], [3, 4]], [5, 6]),
        fmt(5, [[1, 1, 1], [2, 2, 2]], [1, 3]),
        fmt(3, [[1, 2, 0, 1], [2, 1, 0, 2], [0, 0, 0, 0]], [1, 2, 0]),
        fmt(2147483647, [[2147483646, 1000000000000000000], [-3, 5], [1, 1]], [-1, 7, 2]),
        fmt(2, [[0, 0, 0]], [0]),
    ]


def is_prime(x):
    if x < 2:
        return False
    i = 2
    while i * i <= x:
        if x % i == 0:
            return False
        i += 1
    return True


def rand_prime(rng):
    kind = rng.randrange(5)
    if kind == 0:
        return rng.choice([2, 3, 5, 7, 11, 13])
    if kind == 1:
        return rng.choice([998244353, 1000000007, 2147483647, 2147483629, 2147483587])
    lo = [100, 10 ** 6, 2 ** 30][kind - 2]
    x = rng.randint(lo, 2 ** 31 - 1)
    while not is_prime(x):
        x -= 1
    return x


def disguise(rng, v, p, wide):
    """Write residue v as some integer congruent to it mod p."""
    if not wide:
        return v - p if rng.random() < 0.2 else v
    k = rng.randint(-(BIG + v) // p, (BIG - v) // p)
    return v + k * p


def matrix(rng, p, n, m, r):
    if r is None:
        return [[rng.randrange(p) if rng.random() < 0.7 else 0 for _ in range(m)] for _ in range(n)]
    left = [[rng.randrange(p) for _ in range(r)] for _ in range(n)]
    right = [[rng.randrange(p) for _ in range(m)] for _ in range(r)]
    if rng.random() < 0.5:
        for row in right:
            for j in rng.sample(range(m), m // 2):
                row[j] = 0
    return [[sum(left[i][k] * right[k][j] for k in range(r)) % p for j in range(m)] for i in range(n)]


def case(rng, p, n, m, r=None, consistent=None, dense=False):
    if r is None and not dense and rng.random() < 0.7:
        r = rng.randint(0, min(n, m))
    a = matrix(rng, p, n, m, r)
    if consistent if consistent is not None else rng.random() < 0.6:
        x = [rng.randrange(p) for _ in range(m)]
        b = [sum(u * v for u, v in zip(row, x)) % p for row in a]
    else:
        b = [rng.randrange(p) for _ in range(n)]
    wide = rng.random() < 0.4
    a = [[disguise(rng, v, p, wide) for v in row] for row in a]
    b = [disguise(rng, v, p, wide) for v in b]
    return fmt(p, a, b)


def hidden(rng):
    cases = [case(rng, 2147483647, 150, 150, dense=True), case(rng, 1000000007, 150, 120, 100, True), case(rng, 2, 120, 150)]
    for _ in range(42):
        n, m = (rng.randint(1, s) for s in rng.choice([(3, 3), (6, 6), (12, 12), (40, 40)]))
        cases.append(case(rng, rand_prime(rng), n, m))
    return cases
