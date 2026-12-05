def suffix_array(s):
    n = len(s)
    sa = list(range(n))
    rank = [ord(c) for c in s]
    k = 1
    while True:
        key = [rank[i] * (n + 128) + (rank[i + k] + 1 if i + k < n else 0) for i in range(n)]
        sa.sort(key=key.__getitem__)
        new = [0] * n
        for a, b in zip(sa, sa[1:]):
            new[b] = new[a] + (key[a] != key[b])
        rank = new
        if rank[sa[-1]] == n - 1:
            return sa, rank
        k *= 2


def solve(inp: str) -> str:
    lines = inp.split("\n")
    n, s = int(lines[0]), lines[1]
    assert len(s) == n
    sa, rank = suffix_array(s)
    lcp, h = [0] * n, 0
    for i in range(n):
        if rank[i] == 0:
            h = 0
            continue
        j = sa[rank[i] - 1]
        while i + h < n and j + h < n and s[i + h] == s[j + h]:
            h += 1
        lcp[rank[i]] = h
        if h:
            h -= 1
    distinct = n * (n + 1) // 2 - sum(lcp)
    return f"{distinct}\n{' '.join(map(str, sa))}\n{' '.join(map(str, lcp))}\n"


def fmt(s):
    return f"{len(s)}\n{s}\n"


def fib_word(n, a="a", b="b"):
    x, y = b, a
    while len(y) < n:
        x, y = y, y + x
    return y[:n]


def public():
    return [fmt("banana"), fmt("aaaa"), fmt("z"), fmt("abracadabra"), fmt("mississippi")]


def hidden(rng):
    N = 200000
    cases = [fmt("a" * N), fmt(fib_word(N)), fmt("".join(rng.choice("ab") for _ in range(N))),
             fmt(("abcab" * N)[:N - 1] + "a")]
    for i in range(40):
        n = rng.choice([1, 2, 3, 5, 10, 50, 300, 2000, 10000])
        kind = rng.randrange(5)
        if kind == 0:
            s = "".join(rng.choice("abcdefghijklmnopqrstuvwxyz"[:rng.randint(1, 26)]) for _ in range(n))
        elif kind == 1:
            s = fib_word(n, *rng.sample("xyz", 2))
        elif kind == 2:
            p = "".join(rng.choice("abc") for _ in range(rng.randint(1, 7)))
            s = (p * n)[:n]
        elif kind == 3:
            s = rng.choice("qz") * n
        else:
            p = "".join(rng.choice("ab") for _ in range(rng.randint(1, 30)))
            s = "".join(p if rng.random() < 0.8 else rng.choice("abc") for _ in range(n))[:n]
        cases.append(fmt(s))
    return cases
