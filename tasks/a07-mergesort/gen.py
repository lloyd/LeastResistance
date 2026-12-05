def count(a):
    if len(a) <= 1:
        return a, 0
    mid = len(a) // 2
    left, x = count(a[:mid])
    right, y = count(a[mid:])
    out, inv, i, j = [], x + y, 0, 0
    while i < len(left) and j < len(right):
        if right[j] < left[i]:
            out.append(right[j])
            inv += len(left) - i
            j += 1
        else:
            out.append(left[i])
            i += 1
    out += left[i:] + right[j:]
    return out, inv


def solve(inp: str) -> str:
    lines = inp.split("\n")
    a = [int(t) for t in lines[1].split()]
    assert len(a) == int(lines[0])
    s, inv = count(a)
    return f"{inv}\n{' '.join(map(str, s))}\n"


def fmt(a):
    return f"{len(a)}\n{' '.join(map(str, a))}\n"


def public():
    return [fmt([3, 1, 2, 5, 4]), fmt([2, 2, 2]), fmt([4, 3, 2, 1]), fmt([7]), fmt([1, -1, 1, -1, 1, -1])]


def hidden(rng):
    B = 10 ** 9
    cases = [fmt(list(range(100000, 0, -1))), fmt(list(range(100000))), fmt([B, -B] * 50000)]
    for i in range(37):
        n = rng.choice([1, 2, 3, 10, 100, 1000, 10000]) if i < 33 else 100000
        lim = rng.choice([1, 10, B])
        a = [rng.randint(-lim, lim) for _ in range(n)]
        if rng.random() < 0.2:
            a.sort(reverse=rng.random() < 0.5)
            for _ in range(n // 20):
                x, y = rng.randrange(n), rng.randrange(n)
                a[x], a[y] = a[y], a[x]
        cases.append(fmt(a))
    return cases
