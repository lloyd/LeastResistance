def rotate(m):
    return [list(row) for row in zip(*m[::-1])]


def spiral(m):
    out = []
    m = [row[:] for row in m]
    while m:
        out += m.pop(0)
        if m and m[0]:
            for row in m:
                out.append(row.pop())
        if m:
            out += m.pop()[::-1]
        if m and m[0]:
            for row in m[::-1]:
                out.append(row.pop(0))
        m = [row for row in m if row]
    return out


def solve(inp: str) -> str:
    lines = inp.split("\n")
    r, c, k = map(int, lines[0].split())
    m = [[int(t) for t in lines[1 + i].split()] for i in range(r)]
    assert all(len(row) == c for row in m)
    for _ in range(k % 4):
        m = rotate(m)
    body = "".join(" ".join(map(str, row)) + "\n" for row in m)
    return body + " ".join(map(str, spiral(m))) + "\n"


def fmt(m, k):
    return f"{len(m)} {len(m[0])} {k}\n" + "".join(" ".join(map(str, row)) + "\n" for row in m)


def public():
    return [fmt([[1, 2, 3], [4, 5, 6]], 1), fmt([[1, 2, 3], [4, 5, 6], [7, 8, 9]], 0), fmt([[1, 2, 3, 4]], 6),
            fmt([[1], [2], [3]], 3), fmt([[1, 2], [3, 4], [5, 6], [7, 8]], 1000000001)]


def hidden(rng):
    B = 10 ** 9
    cases = [fmt([[7]], 10 ** 9), fmt([[B, -B]], 999999999)]
    for i in range(38):
        r = rng.choice([1, 2, 3, 4, 5, 17, 50]) if i < 35 else 300
        c = rng.choice([1, 2, 3, 4, 6, 13, 50]) if i < 35 else rng.choice([1, 299, 300])
        k = rng.choice([0, 1, 2, 3, 4, 5, rng.randint(0, 10 ** 9)])
        lim = rng.choice([9, B])
        cases.append(fmt([[rng.randint(-lim, lim) for _ in range(c)] for _ in range(r)], k))
    return cases
