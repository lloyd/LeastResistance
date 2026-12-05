from math import gcd

LIM = 2 ** 63 - 1
BIG = 10 ** 18


class Overflow(Exception):
    pass


def ck(*vs):
    for v in vs:
        if abs(v) > LIM:
            raise Overflow
    return vs[0]


def norm(n, d):
    g = gcd(n, d)
    n, d = n // g, d // g
    return (-n, -d) if d < 0 else (n, d)


def add(a, b, c, d):
    g = ck(gcd(b, d))
    x, y = ck(a * (d // g)), ck(c * (b // g))
    t = ck(x + y)
    g2 = gcd(t, g)
    return t // g2, ck((b // g) * (d // g2))


def mul(a, b, c, d):
    g1, g2 = gcd(a, d), gcd(c, b)
    return ck((a // g1) * (c // g2)), ck((b // g2) * (d // g1))


def cf(n, d):
    out = []
    while True:
        q, r = divmod(n, d)
        out.append(q)
        if r == 0:
            break
        n, d = d, r
    return f"[{out[0]}" + ("; " + ", ".join(map(str, out[1:])) if len(out) > 1 else "") + "]"


def run(op, args):
    a, b = norm(*args[0])
    if op == "floor":
        return str(a // b)
    if op == "cf":
        return cf(a, b)
    c, d = norm(*args[1])
    if op == "div":
        if c == 0:
            return "division by zero"
        op, c, d = "mul", (d if c > 0 else -d), abs(c)
    if op == "mul":
        n, m = mul(a, b, c, d)
    else:
        n, m = add(a, b, -c if op in ("sub", "cmp") else c, d)
    if op == "cmp":
        return "<" if n < 0 else ">" if n > 0 else "="
    return f"{n}/{m}"


def parse(tok):
    n, d = tok.split("/")
    return int(n), int(d)


def solve(inp: str) -> str:
    lines = inp.split("\n")
    out = []
    for line in lines[1:1 + int(lines[0])]:
        op, *args = line.split()
        out.append(run(op, [parse(t) for t in args]))
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(["add 1/2 1/3", "sub 1/2 3/4", "mul -2/3 9/4", "div 1/2 0/7", "cmp 2/4 -3/-6"]),
        fmt(["floor -7/2", "floor 7/-2", "cf 415/93", "cf -415/93", "cf 6/3"]),
        fmt(["add 1000000000000000000/999999999999999999 1/999999999999999999",
             "mul 999999999999999999/1000000000 1000000000/999999999999999998",
             "cmp 999999999999999999/700000000000000000 999999999999999997/500000000000000000",
             "sub 999999999999999999/700000000000000000 999999999999999997/500000000000000000"]),
        fmt(["div -6/4 -3/8", "sub 0/-5 0/3", "add 5/-10 1/2", "mul 0/9 -4/7", "div 7/1 -1/1"]),
        fmt(["cmp 1/3 1/2", "cmp -1/3 -1/2", "floor 0/5", "cf -1/1", "cf 1/1000000000000000000",
             "sub -1000000000000000000/1 1000000000000000000/1"]),
    ]


def rint(rng, mag):
    return rng.randint(-mag, mag)


def rden(rng, mag):
    d = rng.randint(1, mag)
    return -d if rng.random() < 0.2 else d


def frac(rng, mag):
    return rint(rng, mag), rden(rng, mag)


def scaled(rng, k, mag):
    """A fraction n/d whose (unreduced) parts are multiples of k, so the
    reduced form is what matters."""
    m = max(1, BIG // k)
    s = rng.randint(1, min(m, mag))
    return rint(rng, mag) * s, rden(rng, mag) * s


def operand_pair(rng):
    kind = rng.randrange(6)
    if kind == 0:
        m = rng.choice([3, 20, 1000])
        return frac(rng, m), frac(rng, m)
    if kind == 1:
        return frac(rng, BIG), frac(rng, BIG)
    if kind == 2:
        g = rng.randint(10 ** 6, 10 ** 12)
        mb = BIG // g
        x = rng.randint(1, min(mb, 10 ** rng.randint(1, 6)))
        y = rng.randint(1, min(mb, 10 ** rng.randint(1, 6)))
        am = min(BIG, LIM // max(x, y))
        return (rint(rng, am), g * x * rng.choice([1, -1])), (rint(rng, am), g * y)
    if kind == 3:
        k = rng.randint(10 ** 6, 10 ** 9)
        x, w = rng.randint(1, BIG // k), rng.randint(1, BIG // k)
        z, y = rint(rng, 10 ** rng.randint(1, 9)), rden(rng, 10 ** rng.randint(1, 9))
        p, q = (k * x * rng.choice([1, -1]), y), (z, k * w)
        return (p, q) if rng.random() < 0.5 else (q, p)
    if kind == 4:
        a, b = frac(rng, BIG)
        s = rng.choice([1, -1])
        return (a, b), (a + s * rng.randint(0, 3), b + rng.randint(0, 3) * s) if b + 3 < BIG else (a, b)
    k = rng.randint(1, 10 ** 9)
    return scaled(rng, k, 10 ** 9), scaled(rng, k, 10 ** 9)


def valid(f):
    return f[1] != 0 and abs(f[0]) <= BIG and abs(f[1]) <= BIG


def gen_op(rng):
    op = rng.choice(["add", "sub", "mul", "div", "cmp", "add", "sub", "mul", "div", "cmp", "floor", "cf"])
    for _ in range(1000):
        x, y = operand_pair(rng)
        if rng.random() < 0.03:
            y = (0, rden(rng, 100))
        if not (valid(x) and valid(y)):
            continue
        args = [x] if op in ("floor", "cf") else [x, y]
        try:
            run(op, args)
        except Overflow:
            continue
        return f"{op} " + " ".join(f"{n}/{d}" for n, d in args)
    return "floor 1/1"


def hidden(rng):
    cases = []
    for i in range(40):
        q = rng.choice([1, 5, 30, 200, 2000]) if i < 37 else 40000
        cases.append(fmt([gen_op(rng) for _ in range(q)]))
    return cases
