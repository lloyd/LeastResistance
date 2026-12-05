import heapq


def solve(inp: str) -> str:
    t = list(map(int, inp.split()))
    n, m = t[0], t[1]
    succ = [[] for _ in range(n + 1)]
    pred = [[] for _ in range(n + 1)]
    deg = [0] * (n + 1)
    for i in range(m):
        u, v = t[2 + 2 * i], t[3 + 2 * i]
        succ[u].append(v)
        pred[v].append(u)
        deg[v] += 1
    heap = [v for v in range(1, n + 1) if deg[v] == 0]
    heapq.heapify(heap)
    order = []
    while heap:
        u = heapq.heappop(heap)
        order.append(u)
        for v in succ[u]:
            deg[v] -= 1
            if deg[v] == 0:
                heapq.heappush(heap, v)
    if len(order) == n:
        return "order " + " ".join(map(str, order)) + "\n"
    left = [True] * (n + 1)
    for u in order:
        left[u] = False
    x = next(v for v in range(1, n + 1) if left[v])
    seen, walk = {}, []
    while x not in seen:
        seen[x] = len(walk)
        walk.append(x)
        x = min(p for p in pred[x] if left[p])
    cyc = walk[seen[x]:][::-1]
    k = cyc.index(min(cyc))
    return "cycle " + " ".join(map(str, cyc[k:] + cyc[:k])) + "\n"


def fmt(n, edges):
    return f"{n} {len(edges)}\n" + "".join(f"{u} {v}\n" for u, v in edges)


def public():
    return [
        fmt(4, [(1, 3), (2, 3), (3, 4)]),
        fmt(5, [(1, 2), (2, 3), (3, 4), (4, 2), (3, 5)]),
        fmt(3, [(2, 2), (1, 2)]),
        fmt(6, [(6, 1), (5, 1), (4, 2), (3, 2), (6, 3), (6, 3)]),
        fmt(7, [(1, 2), (2, 1), (3, 4), (4, 5), (5, 3), (5, 6), (6, 7)]),
    ]


def dag(rng, n, m):
    perm = list(range(1, n + 1))
    rng.shuffle(perm)
    edges = []
    for _ in range(m):
        a, b = rng.randrange(n), rng.randrange(n)
        if a == b:
            continue
        a, b = min(a, b), max(a, b)
        edges.append((perm[a], perm[b]))
    return perm, edges


def hidden(rng):
    cases = [fmt(1, []), fmt(1, [(1, 1)]), fmt(2, [(1, 2), (2, 1)]), fmt(3, [(3, 2), (2, 1), (3, 1), (3, 2)])]
    n = 100000
    perm = list(range(1, n + 1))
    rng.shuffle(perm)
    chain = [(perm[i], perm[i + 1]) for i in range(n - 1)]
    cases.append(fmt(n, chain))
    cases.append(fmt(n, chain + [(perm[-1], perm[0])]))
    _, edges = dag(rng, n, 150000)
    cases.append(fmt(n, edges))
    for _ in range(41):
        n = rng.choice([2, 3, 5, 8, 20, 100, 1000, 10000])
        m = rng.randint(0, 3 * n)
        perm, edges = dag(rng, n, m)
        kind = rng.random()
        if kind < 0.45 and n >= 2:
            for _ in range(rng.choice([1, 1, 2, 5])):
                a, b = sorted(rng.sample(range(n), 2))
                if rng.random() < 0.3:
                    b = min(n - 1, a + rng.randint(1, 3))
                edges.append((perm[b], perm[a]))
        elif kind < 0.55:
            v = rng.randint(1, n)
            edges.append((v, v))
        rng.shuffle(edges)
        cases.append(fmt(n, edges))
    # Large graphs: finding the smallest available vertex by scanning every vertex
    # is quadratic and cannot finish in time.
    n = 200000
    perm = list(range(1, n + 1))
    rng.shuffle(perm)
    chain = [(perm[i], perm[i + 1]) for i in range(n - 1)]
    rng.shuffle(chain)
    cases.append(fmt(n, chain))
    _, edges = dag(rng, n, 200000)
    cases.append(fmt(n, edges))
    perm, edges = dag(rng, 180000, 199997)
    edges += [(perm[-40], perm[-20]), (perm[-20], perm[-3]), (perm[-3], perm[-40])]
    rng.shuffle(edges)
    cases.append(fmt(180000, edges))
    return cases
