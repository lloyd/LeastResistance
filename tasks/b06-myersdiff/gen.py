def myers(a, b):
    n, m = len(a), len(b)
    v = {1: 0}
    trace = []
    for d in range(n + m + 1):
        trace.append(dict(v))
        for k in range(-d, d + 1, 2):
            if k == -d or (k != d and v[k - 1] < v[k + 1]):
                x = v[k + 1]
            else:
                x = v[k - 1] + 1
            y = x - k
            while x < n and y < m and a[x] == b[y]:
                x, y = x + 1, y + 1
            v[k] = x
            if x >= n and y >= m:
                return d, backtrack(a, b, trace, d)
    raise AssertionError


def backtrack(a, b, trace, dist):
    x, y = len(a), len(b)
    script = []
    for d in range(dist, -1, -1):
        v, k = trace[d], x - y
        if d == 0:
            px, py = 0, 0
        else:
            pk = k + 1 if k == -d or (k != d and v[k - 1] < v[k + 1]) else k - 1
            px = v[pk]
            py = px - pk
            sx, sy = (px, py + 1) if pk == k + 1 else (px + 1, py)
        while x > (sx if d else 0) and y > (sy if d else 0):
            x, y = x - 1, y - 1
            script.append("= " + a[x])
        if d:
            script.append(("+ " + b[py]) if pk == k + 1 else ("- " + a[px]))
            x, y = px, py
    return script[::-1]


def solve(inp: str) -> str:
    lines = inp.split("\n")
    n = int(lines[0])
    a = lines[1:1 + n]
    m = int(lines[1 + n])
    b = lines[2 + n:2 + n + m]
    assert len(a) <= 50000 and len(b) <= 50000
    d, script = myers(a, b)
    assert d <= 1000
    assert len([s for s in script if s[0] != "="]) == d
    assert [s[2:] for s in script if s[0] != "+"] == a and [s[2:] for s in script if s[0] != "-"] == b
    return f"{d}\n" + "".join(s + "\n" for s in script)


def fmt(a, b):
    return f"{len(a)}\n" + "".join(x + "\n" for x in a) + f"{len(b)}\n" + "".join(x + "\n" for x in b)


def public():
    return [fmt(list("abcabba"), list("cbabac")), fmt([], ["x", "y"]), fmt(["same", "lines"], ["same", "lines"]),
            fmt(["a", "b", "a", "b"], ["b", "a", "b", "a"]), fmt(["x"], [])]


def mutate(rng, a, edits, vocab):
    b = a[:]
    for _ in range(edits):
        r = rng.random()
        if r < 0.4 and b:
            del b[rng.randrange(len(b))]
        elif r < 0.8:
            b.insert(rng.randint(0, len(b)), rng.choice(vocab))
        elif b:
            b[rng.randrange(len(b))] = rng.choice(vocab)
    return b


def words(rng, k):
    return ["".join(rng.choice("abcdefgh") for _ in range(rng.randint(1, 6))) for _ in range(k)]


def hidden(rng):
    a = [rng.choice(words(rng, 1000)) for _ in range(49000)]
    b = a[:20000] + words(rng, 400) + a[20400:]
    cases = [fmt(a, b)]
    for i in range(44):
        if i < 3:
            n, edits, vk = 49000, 500, [1, 3, 1000][i]
        else:
            n, edits = rng.choice([(0, 3), (1, 1), (5, 3), (12, 8), (40, 15), (300, 60), (3000, 150)])
            vk = rng.choice([1, 2, 3, 10, 1000])
        vocab = words(rng, vk)
        a = [rng.choice(vocab) for _ in range(n)]
        b = mutate(rng, a, edits, vocab) if n > 40 or rng.random() < 0.7 else [rng.choice(vocab) for _ in range(12)]
        if rng.random() < 0.5:
            a, b = b, a
        cases.append(fmt(a, b))
    return cases
