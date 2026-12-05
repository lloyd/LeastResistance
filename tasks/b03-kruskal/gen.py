def solve(inp: str) -> str:
    t = list(map(int, inp.split()))
    n, m = t[0], t[1]
    edges = [(t[4 + 3 * i], i + 1, t[2 + 3 * i], t[3 + 3 * i]) for i in range(m)]
    edges.sort()
    parent = list(range(n + 1))
    size = [1] * (n + 1)

    def find(x):
        r = x
        while parent[r] != r:
            r = parent[r]
        while parent[x] != r:
            parent[x], x = r, parent[x]
        return r

    total, chosen = 0, []
    for w, i, u, v in edges:
        a, b = find(u), find(v)
        if a == b:
            continue
        if size[a] < size[b] or (size[a] == size[b] and a > b):
            a, b = b, a
        parent[b] = a
        size[a] += size[b]
        total += w
        chosen.append(i)
    return (f"weight {total}\ncomponents {n - len(chosen)}\n"
            + " ".join(["edges"] + [str(i) for i in chosen]) + "\n"
            + " ".join(["parent"] + [str(p) for p in parent[1:]]) + "\n")


def fmt(n, edges):
    return f"{n} {len(edges)}\n" + "".join(f"{u} {v} {w}\n" for u, v, w in edges)


def public():
    return [
        fmt(4, [(1, 2, 3), (2, 3, 1), (3, 4, 2), (4, 1, 4), (1, 3, 2)]),
        fmt(5, [(1, 2, 7), (3, 4, -2), (4, 3, -2)]),
        fmt(6, [(5, 6, 1), (3, 4, 1), (1, 2, 1), (2, 4, 1), (6, 1, 1), (1, 1, -5), (2, 3, 0)]),
        fmt(1, []),
        fmt(7, [(7, 6, 5), (6, 5, 5), (5, 4, 5), (4, 3, 5), (3, 2, 5), (2, 1, 5), (1, 7, 5), (4, 1, 4)]),
    ]


def hidden(rng):
    B = 10 ** 9
    cases = [fmt(2, [(1, 2, B), (2, 1, -B)]), fmt(3, [(1, 1, 0), (2, 2, 0)]), fmt(100000, [])]
    n = 100000
    cases.append(fmt(n, [(i, i + 1, B) for i in range(n - 1, 0, -1)]))
    cases.append(fmt(n, [(rng.randint(1, n), rng.randint(1, n), rng.randint(-B, B)) for _ in range(80000)]))
    cases.append(fmt(n, [(rng.randint(1, n), rng.randint(1, n), rng.randint(0, 3)) for _ in range(80000)]))
    for _ in range(40):
        n = rng.choice([2, 3, 5, 8, 20, 100, 1000, 10000])
        m = rng.randint(0, 3 * n)
        lim = rng.choice([0, 1, 5, 100, B])
        lo = rng.choice([-lim, 0])
        edges = [(rng.randint(1, n), rng.randint(1, n), rng.randint(lo, lim)) for _ in range(m)]
        cases.append(fmt(n, edges))
    return cases
