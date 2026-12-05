from bisect import bisect_left, bisect_right


def solve(inp: str) -> str:
    lines = inp.split("\n")
    n = int(lines[0])
    a = [int(t) for t in lines[1].split()]
    assert len(a) == n
    q = int(lines[2])
    out = []
    for line in lines[3:3 + q]:
        x = int(line)
        out.append(f"{bisect_left(a, x)} {bisect_right(a, x)}\n")
    return "".join(out)


def fmt(a, qs):
    return f"{len(a)}\n{' '.join(map(str, a))}\n{len(qs)}\n" + "".join(f"{x}\n" for x in qs)


def public():
    return [fmt([1, 3, 3, 3, 7], [3, 0, 8]), fmt([-4], [-4, -5]), fmt([2, 2, 2, 2], [2, 3]),
            fmt([-10, -5, 0, 5, 10], [-11, -10, -7, 0, 10, 11]), fmt([1, 1, 2, 2, 3, 3], [2])]


def hidden(rng):
    B = 10 ** 9
    cases = [fmt([B] * 100000, [B, -B, B - 1] * 10), fmt([-B, B], [-B, 0, B, -B + 1, B - 1])]
    for i in range(38):
        n = rng.choice([1, 2, 3, 10, 100, 5000]) if i < 34 else 100000
        q = rng.choice([1, 10, 100, 2000]) if i < 34 else 100000
        lim = rng.choice([5, 1000, B])
        a = sorted(rng.randint(-lim, lim) for _ in range(n))
        qs = [rng.choice(a) + rng.choice([-1, 0, 0, 1]) if rng.random() < 0.7 else rng.randint(-B, B) for _ in range(q)]
        qs = [max(-B, min(B, x)) for x in qs]
        cases.append(fmt(a, qs))
    return cases
