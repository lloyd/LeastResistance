def fib(n, p):
    def go(n):
        if n == 0:
            return 0, 1
        a, b = go(n >> 1)
        c = a * ((2 * b - a) % p) % p
        d = (a * a + b * b) % p
        return (d, (c + d) % p) if n & 1 else (c, d)
    return go(n)[0]


def solve(inp: str) -> str:
    lines = inp.split("\n")
    out = []
    for line in lines[1:1 + int(lines[0])]:
        n, p = map(int, line.split())
        out.append(f"{fib(n, p)}\n")
    return "".join(out)


def fmt(qs):
    return f"{len(qs)}\n" + "".join(f"{n} {p}\n" for n, p in qs)


def public():
    return [fmt([(0, 7), (1, 7), (10, 1000)]), fmt([(90, 1000000007)]), fmt([(100, 2), (5, 5)]),
            fmt([(10 ** 18, 1000000007)]), fmt([(50, 2147483647), (51, 2147483647)])]


def hidden(rng):
    P = 2147483647
    cases = [fmt([(10 ** 18, P), (10 ** 18 - 1, P), (2 ** 53 + 1, P), (0, 2), (1, 2)]),
             fmt([(n, P) for n in range(100)])]
    for i in range(38):
        q = rng.choice([1, 10, 100]) if i < 35 else 10000
        qs = []
        for _ in range(q):
            n = rng.choice([rng.randint(0, 100), rng.randint(0, 10 ** 9), rng.randint(0, 10 ** 18)])
            p = rng.choice([2, 3, 10, 1000000007, P, rng.randint(2, P), rng.randint(P // 2, P)])
            qs.append((n, p))
        cases.append(fmt(qs))
    return cases
