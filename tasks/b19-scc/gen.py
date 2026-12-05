import heapq


def solve(inp: str) -> str:
    t = list(map(int, inp.split()))
    n, m = t[0], t[1]
    adj = [[] for _ in range(n + 1)]
    for i in range(m):
        adj[t[2 + 2 * i]].append(t[3 + 2 * i])
    index = [0] * (n + 1)
    low = [0] * (n + 1)
    comp = [0] * (n + 1)
    onstack = [False] * (n + 1)
    stack, k, counter = [], 0, 0
    for root in range(1, n + 1):
        if index[root]:
            continue
        work = [(root, 0)]
        while work:
            v, i = work.pop()
            if i == 0:
                counter += 1
                index[v] = low[v] = counter
                stack.append(v)
                onstack[v] = True
            else:
                low[v] = min(low[v], low[adj[v][i - 1]])
            while i < len(adj[v]):
                w = adj[v][i]
                if not index[w]:
                    work.append((v, i + 1))
                    work.append((w, 0))
                    break
                if onstack[w]:
                    low[v] = min(low[v], index[w])
                i += 1
            else:
                if low[v] == index[v]:
                    k += 1
                    while True:
                        w = stack.pop()
                        onstack[w] = False
                        comp[w] = k
                        if w == v:
                            break
    members = [[] for _ in range(k + 1)]
    for v in range(1, n + 1):
        members[comp[v]].append(v)
    pairs = {(comp[u], comp[v]) for u in range(1, n + 1) for v in adj[u] if comp[u] != comp[v]}
    deg = [0] * (k + 1)
    out = [[] for _ in range(k + 1)]
    for a, b in pairs:
        deg[b] += 1
        out[a].append(b)
    heap = [(members[c][0], c) for c in range(1, k + 1) if deg[c] == 0]
    heapq.heapify(heap)
    lines = [f"{k} {len(pairs)}"]
    while heap:
        _, c = heapq.heappop(heap)
        lines.append(" ".join(map(str, members[c])))
        for d in out[c]:
            deg[d] -= 1
            if deg[d] == 0:
                heapq.heappush(heap, (members[d][0], d))
    return "\n".join(lines) + "\n"


def fmt(n, edges):
    return f"{n} {len(edges)}\n" + "".join(f"{u} {v}\n" for u, v in edges)


def public():
    return [
        fmt(5, [(1, 2), (2, 1), (3, 4), (4, 5), (5, 3), (2, 3)]),
        fmt(4, []),
        fmt(6, [(6, 5), (5, 6), (6, 1), (2, 1), (3, 3), (4, 2), (4, 2)]),
        fmt(3, [(1, 2), (2, 3), (3, 1), (1, 1)]),
        fmt(8, [(8, 1), (1, 7), (7, 8), (2, 3), (3, 2), (4, 2), (5, 4), (6, 5), (3, 6), (7, 4), (1, 5)]),
    ]


def clustered(rng, n, m, groups):
    label = [rng.randrange(groups) for _ in range(n + 1)]
    edges = []
    while len(edges) < m:
        u, v = rng.randint(1, n), rng.randint(1, n)
        if label[u] < label[v] or (label[u] == label[v] and rng.random() < 0.5) or rng.random() < 0.02:
            edges.append((u, v))
    return edges


def hidden(rng):
    cases = [fmt(1, []), fmt(1, [(1, 1)]), fmt(2, [(2, 1), (2, 1)])]
    n = 100000
    perm = list(range(1, n + 1))
    rng.shuffle(perm)
    cycle = [(perm[i], perm[(i + 1) % n]) for i in range(n)]
    rng.shuffle(cycle)
    cases.append(fmt(n, cycle))
    cases.append(fmt(n, [(perm[i], perm[i + 1]) for i in range(n - 1)]))
    cases.append(fmt(n, clustered(rng, n, 150000, 2000)))
    for _ in range(40):
        n = rng.choice([2, 3, 5, 8, 20, 100, 1000, 10000])
        m = rng.randint(0, 3 * n)
        if rng.random() < 0.5:
            edges = clustered(rng, n, m, rng.randint(1, max(1, n // 3)))
        else:
            edges = [(rng.randint(1, n), rng.randint(1, n)) for _ in range(m)]
        cases.append(fmt(n, edges))
    # Many components: finding the next one by scanning them all is quadratic
    # and cannot finish in time.
    n = 100000
    for gap in (40, 7, 1000):
        perm = list(range(1, n + 1))
        rng.shuffle(perm)
        edges = [(perm[i], perm[i + 1]) for i in range(n - 1)]
        edges += [(perm[i + rng.randint(1, 3)], perm[i]) for i in range(0, n - 3, gap)]
        edges += [(perm[i], perm[i + rng.randint(1, 50)]) for i in range(0, n - 50, 3)]
        rng.shuffle(edges)
        cases.append(fmt(n, edges))
    return cases
