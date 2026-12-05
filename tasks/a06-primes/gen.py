from bisect import bisect_right

LIMIT = 2000100
_primes = None


def primes():
    global _primes
    if _primes is None:
        sieve = bytearray([1]) * (LIMIT + 1)
        sieve[0] = sieve[1] = 0
        for i in range(2, int(LIMIT ** 0.5) + 1):
            if sieve[i]:
                sieve[i * i::i] = bytes(len(range(i * i, LIMIT + 1, i)))
        _primes = [i for i in range(LIMIT + 1) if sieve[i]]
    return _primes


def solve(inp: str) -> str:
    ps = primes()
    lines = inp.split("\n")
    out = []
    for line in lines[1:1 + int(lines[0])]:
        c = bisect_right(ps, int(line))
        out.append(f"{c} {ps[c] - ps[c - 1]}\n")
    return "".join(out)


def fmt(ns):
    return f"{len(ns)}\n" + "".join(f"{n}\n" for n in ns)


def public():
    return [fmt([2, 10, 24]), fmt([3]), fmt([100, 97]), fmt([4, 5, 6, 7, 8, 9]), fmt([1000000])]


def hidden(rng):
    ps = primes()
    cases = [fmt([2000000, 1999999, 1999993, 2]), fmt(list(range(2, 200)))]
    for i in range(38):
        q = rng.choice([1, 10, 100, 1000]) if i < 35 else 100000
        hi = rng.choice([30, 1000, 2000000])
        ns = []
        for _ in range(q):
            if rng.random() < 0.3:
                p = ps[rng.randrange(0, bisect_right(ps, hi))]
                ns.append(min(2000000, max(2, p + rng.choice([-1, 0, 1]))))
            else:
                ns.append(rng.randint(2, hi))
        cases.append(fmt(ns))
    return cases
