import heapq

MOD = 1_000_000_007
INF = float("inf")


def solve(inp: str) -> str:
    t = list(map(int, inp.split()))
    n, m, s = t[0], t[1], t[2]
    adj = [[] for _ in range(n + 1)]
    edges = []
    for i in range(m):
        u, v, w = t[3 + 3 * i: 6 + 3 * i]
        adj[u].append((v, w))
        edges.append((u, v, w))
    dist = [INF] * (n + 1)
    ways = [0] * (n + 1)
    dist[s], ways[s] = 0, 1
    heap = [(0, s)]
    while heap:
        d, u = heapq.heappop(heap)
        if d > dist[u]:
            continue
        for v, w in adj[u]:
            nd = d + w
            if nd < dist[v]:
                dist[v], ways[v] = nd, ways[u]
                heapq.heappush(heap, (nd, v))
            elif nd == dist[v]:
                ways[v] = (ways[v] + ways[u]) % MOD
    pred = [0] * (n + 1)
    for u, v, w in edges:
        if dist[u] + w == dist[v] and (pred[v] == 0 or u < pred[v]):
            pred[v] = u
    q = t[3 + 3 * m]
    out = []
    for x in t[4 + 3 * m: 4 + 3 * m + q]:
        if dist[x] == INF:
            out.append("unreachable")
            continue
        path = [x]
        while path[-1] != s:
            path.append(pred[path[-1]])
        out.append(f"{dist[x]} {ways[x]} " + " ".join(map(str, path[::-1])))
    return "".join(line + "\n" for line in out)


def fmt(n, s, edges, queries):
    return (f"{n} {len(edges)} {s}\n" + "".join(f"{u} {v} {w}\n" for u, v, w in edges)
            + f"{len(queries)}\n" + "".join(f"{x}\n" for x in queries))


def public():
    return [
        fmt(4, 1, [(1, 2, 1), (1, 3, 1), (2, 4, 1), (3, 4, 1)], [4, 1]),
        fmt(5, 2, [(2, 1, 5), (2, 3, 2), (3, 1, 3), (1, 4, 1), (5, 2, 1)], [1, 4, 5, 3]),
        fmt(3, 1, [(1, 2, 1000000000), (1, 2, 1000000000), (2, 3, 1000000000), (2, 2, 1)], [3, 2]),
        fmt(6, 6, [(6, 5, 2), (6, 4, 1), (4, 5, 1), (5, 1, 1), (4, 2, 2), (2, 1, 1), (3, 1, 7)], [1, 2, 3]),
        fmt(2, 1, [], [2, 1, 2]),
    ]


def random_graph(rng, n, m, wmax):
    edges = []
    order = list(range(1, n + 1))
    rng.shuffle(order)
    for i in range(1, n):
        if rng.random() < 0.9:
            edges.append((order[rng.randrange(i)], order[i], rng.randint(1, wmax)))
    while len(edges) < m:
        edges.append((rng.randint(1, n), rng.randint(1, n), rng.randint(1, wmax)))
    rng.shuffle(edges)
    return edges


def reach_all(rng, n, m, wmax):
    """A source and m edges over n vertices, a random tree from the source among them."""
    order = list(range(1, n + 1))
    rng.shuffle(order)
    edges = [(order[rng.randrange(i)], order[i], rng.randint(1, wmax)) for i in range(1, n)]
    while len(edges) < m:
        edges.append((rng.randint(1, n), rng.randint(1, n), rng.randint(1, wmax)))
    rng.shuffle(edges)
    return order[0], edges


def grid(rng, k, wmax):
    edges = []
    for r in range(k):
        for c in range(k):
            v = r * k + c + 1
            if c + 1 < k:
                edges.append((v, v + 1, rng.randint(1, wmax)))
            if r + 1 < k:
                edges.append((v, v + k, rng.randint(1, wmax)))
    rng.shuffle(edges)
    return edges


def hidden(rng):
    B = 10 ** 9
    cases = [fmt(1, 1, [], [1]), fmt(1, 1, [(1, 1, 5)], [1, 1])]
    cases.append(fmt(62500, 1, grid(rng, 250, 1), [62500, 31375, 250, 62251]))
    cases.append(fmt(40000, 1, grid(rng, 200, 2), [rng.randint(1, 40000) for _ in range(200)]))
    n = 70000
    chain = [(i, i + 1, B // 2) for i in range(1, n)] + [(i, i + 2, B - (i % 2)) for i in range(1, n - 1, 997)]
    rng.shuffle(chain)
    cases.append(fmt(n, 1, chain, [n, n // 2]))
    n = 80000
    cases.append(fmt(n, rng.randint(1, n), random_graph(rng, n, 85000, B),
                     [rng.randint(1, n) for _ in range(15000)]))
    cases.append(fmt(n, rng.randint(1, n), random_graph(rng, n, 90000, 3),
                     [rng.randint(1, n) for _ in range(20000)]))
    for _ in range(41):
        n = rng.choice([2, 3, 5, 10, 30, 100, 1000, 5000])
        m = rng.randint(0, 4 * n)
        wmax = rng.choice([1, 2, 3, 10, B])
        if rng.random() < 0.2:
            k = rng.randint(2, 30)
            n = k * k
            edges = grid(rng, k, wmax)
        else:
            edges = random_graph(rng, n, m, wmax)
        q = rng.randint(1, min(n, 200))
        cases.append(fmt(n, rng.randint(1, n), edges, [rng.randint(1, n) for _ in range(q)]))
    # Every vertex reachable in a large graph: picking the next vertex by scanning
    # them all is quadratic and cannot finish in time.
    for n, m, wmax in [(180000, 200000, 1000), (180000, 200000, 3), (200000, 200000, 50), (150000, 200000, 99)]:
        s, edges = reach_all(rng, n, m, wmax)
        cases.append(fmt(n, s, edges, [rng.randint(1, n) for _ in range(100)]))
    return cases
