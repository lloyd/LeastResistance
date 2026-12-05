from collections import deque


def solve(inp: str) -> str:
    t = list(map(int, inp.split()))
    n, m, s, sink = t[:4]
    head = [-1] * (n + 1)
    to, cap, nxt = [], [], []
    src = []
    for i in range(m):
        u, v, c = t[4 + 3 * i: 7 + 3 * i]
        src.append((u, v))
        for a, b, k in ((u, v, c), (v, u, 0)):
            to.append(b)
            cap.append(k)
            nxt.append(head[a])
            head[a] = len(to) - 1

    def bfs():
        level = [-1] * (n + 1)
        level[s] = 0
        q = deque([s])
        while q:
            u = q.popleft()
            e = head[u]
            while e != -1:
                if cap[e] and level[to[e]] < 0:
                    level[to[e]] = level[u] + 1
                    q.append(to[e])
                e = nxt[e]
        return level

    flow = 0
    while True:
        level = bfs()
        if level[sink] < 0:
            break
        it = head[:]
        while True:
            path, u = [], s
            while u != sink:
                e = it[u]
                while e != -1 and not (cap[e] and level[to[e]] == level[u] + 1):
                    e = nxt[e]
                it[u] = e
                if e == -1:
                    if not path:
                        break
                    level[u] = -1
                    e = path.pop()
                    u = to[e ^ 1]
                    continue
                path.append(e)
                u = to[e]
            if u != sink:
                break
            f = min(cap[e] for e in path)
            for e in path:
                cap[e] -= f
                cap[e ^ 1] += f
            flow += f
    level = bfs()
    side = [v for v in range(1, n + 1) if level[v] >= 0]
    cut = [i + 1 for i, (u, v) in enumerate(src) if level[u] >= 0 and level[v] < 0]
    return (f"flow {flow}\n" + " ".join(["side"] + list(map(str, side))) + "\n"
            + " ".join(["cut"] + list(map(str, cut))) + "\n")


def fmt(n, s, t, edges):
    return f"{n} {len(edges)} {s} {t}\n" + "".join(f"{u} {v} {c}\n" for u, v, c in edges)


def public():
    return [
        fmt(4, 1, 4, [(1, 2, 3), (1, 3, 2), (2, 3, 1), (2, 4, 2), (3, 4, 3)]),
        fmt(3, 1, 3, [(1, 2, 5), (3, 2, 5)]),
        fmt(4, 4, 1, [(4, 2, 7), (4, 3, 7), (2, 1, 3), (3, 1, 3), (2, 3, 1), (2, 2, 9)]),
        fmt(5, 1, 5, [(1, 2, 1), (2, 3, 1), (3, 4, 1), (4, 5, 1), (1, 3, 1), (3, 5, 1), (2, 1, 4)]),
        fmt(2, 2, 1, [(2, 1, 1000000000), (2, 1, 1000000000), (1, 2, 1000000000)]),
    ]


def layered(rng, layers, width, deg, cmax):
    n = layers * width + 2
    s, t = n - 1, n
    edges = [(s, v, rng.randint(1, cmax)) for v in range(1, width + 1)]
    edges += [((layers - 1) * width + v, t, rng.randint(1, cmax)) for v in range(1, width + 1)]
    for layer in range(layers - 1):
        for v in range(1, width + 1):
            for _ in range(deg):
                a = layer * width + v
                b = (layer + 1) * width + rng.randint(1, width)
                edges.append((a, b, rng.randint(1, cmax)))
                if rng.random() < 0.1:
                    edges.append((b, a, rng.randint(1, cmax)))
    rng.shuffle(edges)
    return n, s, t, edges


def hidden(rng):
    B = 10 ** 9
    cases = [fmt(2, 1, 2, []), fmt(2, 1, 2, [(1, 2, 1)]), fmt(3, 3, 1, [(3, 3, 5), (1, 3, 5)])]
    for layers, width, deg, cmax in [(100, 100, 5, B), (60, 300, 4, 10), (1000, 20, 3, 100)]:
        cases.append(fmt(*layered(rng, layers, width, deg, cmax)))
    n = 5000
    cases.append(fmt(n, 1, n, [(rng.randint(1, n), rng.randint(1, n), rng.randint(1, B)) for _ in range(60000)]))
    for _ in range(40):
        if rng.random() < 0.3:
            cases.append(fmt(*layered(rng, rng.randint(2, 8), rng.randint(1, 8), rng.randint(1, 3),
                                      rng.choice([1, 5, B]))))
            continue
        n = rng.choice([2, 3, 5, 8, 20, 100, 500])
        m = rng.randint(0, 4 * n)
        cmax = rng.choice([1, 3, 100, B])
        s, t = rng.sample(range(1, n + 1), 2)
        edges = [(rng.randint(1, n), rng.randint(1, n), rng.randint(1, cmax)) for _ in range(m)]
        cases.append(fmt(n, s, t, edges))
    # Wide layered graphs with large capacities need many augmenting paths of the
    # same length: one breadth-first search per path cannot finish in time.
    for layers, width in [(120, 100), (80, 150), (140, 100), (100, 140)]:
        cases.append(fmt(*layered(rng, layers, width, 5, B)))
    return cases
