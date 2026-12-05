import heapq
from bisect import insort


def solve(inp: str) -> str:
    """Two heaps: low (negated, a max-heap) holds the smaller ceil(m/2) values,
    so its top is the median; high holds the rest."""
    lines = inp.split("\n")
    q = int(lines[0])
    low, high, out = [], [], []
    for line in lines[1:1 + q]:
        if line == "?":
            out.append(str(-low[0]))
            continue
        if line == "-":
            heapq.heappop(low)
        else:
            x = int(line)
            if low and x > -low[0]:
                heapq.heappush(high, x)
            else:
                heapq.heappush(low, -x)
        if len(low) > len(high) + 1:
            heapq.heappush(high, -heapq.heappop(low))
        elif len(low) < len(high):
            heapq.heappush(low, -heapq.heappop(high))
    return "".join(s + "\n" for s in out)


def solve_sorted(inp):
    lines = inp.split("\n")
    vals, out = [], []
    for line in lines[1:1 + int(lines[0])]:
        if line == "?":
            out.append(str(vals[(len(vals) - 1) // 2]))
        elif line == "-":
            del vals[(len(vals) - 1) // 2]
        else:
            insort(vals, int(line))
    return "".join(s + "\n" for s in out)


def fmt(lines):
    return f"{len(lines)}\n" + "".join(s + "\n" for s in lines)


def script(rng, q, values, p_query, p_remove):
    """values yields the next value to add; queries and removals only when non-empty."""
    lines, m = [], 0
    while len(lines) < q - 2:
        r = rng.random()
        if m and r < p_query:
            lines.append("?")
        elif m and r < p_query + p_remove:
            lines.append("-")
            m -= 1
        else:
            lines.append(str(next(values)))
            m += 1
    if not m:
        lines.append(str(next(values)))
    lines.append("?")
    return lines


def uniform(rng, hi):
    while True:
        yield rng.randint(0, hi)


def descending(rng, hi):
    """Each value is below every earlier one, give or take a little noise."""
    v = hi
    while True:
        v = max(0, v - rng.randint(0, 1))
        yield max(0, v - rng.randint(0, 2))


def inward(rng, hi):
    """Alternately from the bottom and the top, closing in: each value lands
    in the middle of everything added so far."""
    lo, top = 0, hi
    while True:
        yield lo
        yield top
        if lo + 1 < top - 1:
            lo, top = lo + 1, top - 1


def public():
    return [
        fmt(["5", "?", "1", "?", "9", "?", "3", "?"]),
        fmt(["4", "4", "8", "?", "-", "?", "-", "?"]),
        fmt(["10", "20", "30", "40", "-", "?", "-", "?", "0", "?"]),
        fmt(["7", "-", "999999", "?", "2", "2", "2", "?", "-", "-", "?"]),
        fmt(["99999", "0", "50000", "49999", "50001", "?", "-", "?", "-", "?", "-", "?"]),
    ]


def hidden(rng):
    cases = []
    for _ in range(12):
        hi = rng.choice([3, 20, 999999])
        cases.append(fmt(script(rng, rng.randint(1, 30), uniform(rng, hi), 0.3, rng.choice([0.0, 0.1, 0.3]))))
    for _ in range(8):
        cases.append(fmt(script(rng, rng.randint(1000, 50000), uniform(rng, 999999), 0.2, rng.choice([0.0, 0.05, 0.2]))))
    big = [descending, descending, descending, descending, inward, inward, uniform, uniform, descending, inward]
    for make in big:
        cases.append(fmt(script(rng, 500000, make(rng, 999999), 0.12, 0.02)))
    rng.shuffle(cases)
    return cases
