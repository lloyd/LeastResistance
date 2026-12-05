def solve(inp: str) -> str:
    lines = inp.split("\n")
    n = int(lines[0])
    xs = [int(t) for t in lines[1].split()]
    assert len(xs) == n
    s = sum(xs)
    r = (2 * abs(s) * 100 + n) // (2 * n)
    sign = "-" if s < 0 and r > 0 else ""
    return f"sum {s}\nmin {min(xs)}\nmax {max(xs)}\nmean {sign}{r // 100}.{r % 100:02d}\n"


def fmt(xs):
    return f"{len(xs)}\n{' '.join(map(str, xs))}\n"


def public():
    return [fmt([1, 2, 3, 4]), fmt([-1, -1, 0]), fmt([1, 0, 0, 0, 0, 0, 0, -2]), fmt([7]), fmt([5, -5, 1, -1, 3])]


def hidden(rng):
    M = 1000000
    cases = [fmt([M] * 100000), fmt([-M] * 100000), fmt([0]), fmt([-1, 0, 0, 0, 0, 0, 0, 0]),
             fmt([1, 0, 0, 0, 0, 0, 0, 0]), fmt([-1] + [0] * 199), fmt([-5] + [0] * 199)]
    for i in range(33):
        n = rng.choice([1, 2, 3, 7, 8, 40, 200, 1000, 8000]) if i < 30 else 100000
        lim = rng.choice([3, 100, M])
        cases.append(fmt([rng.randint(-lim, lim) for _ in range(n)]))
    return cases
