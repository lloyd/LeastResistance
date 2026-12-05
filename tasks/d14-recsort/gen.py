LOWER = {c: c + 32 for c in range(65, 91)}


def key_fn(col, typ):
    if typ == "s":
        return lambda r: r[col].encode()
    if typ == "i":
        return lambda r: r[col].encode().translate(bytes(LOWER.get(b, b) for b in range(256)))
    if typ == "n":
        return lambda r: int(r[col])
    if typ == "f":
        return lambda r: float(r[col])
    return lambda r: len(r[col])


def parse_keys(spec):
    keys = []
    for k in spec.split(","):
        desc = k.endswith("-")
        k = k.rstrip("-")
        keys.append((int(k[:-1]) - 1, k[-1], desc))
    return keys


def solve(inp: str) -> str:
    lines = inp.split("\n")
    n = int(lines[0])
    keys = parse_keys(lines[1])
    recs = [(line, line.split("|")) for line in lines[2:2 + n]]
    for col, typ, desc in reversed(keys):
        f = key_fn(col, typ)
        recs.sort(key=lambda r, f=f: f(r[1]), reverse=desc)
    return "".join(line + "\n" for line, _ in recs)


def fmt(keys, recs):
    return f"{len(recs)}\n{keys}\n" + "".join("|".join(r) + "\n" for r in recs)


EX1 = fmt("2n,1s", [["pear", "10"], ["apple", "9"], ["Fig", "10"], ["fig", "-3"], ["apple", "10"], ["Apple", "9"]])
EX2 = fmt("1i-,2l", [["b", "ééé"], ["B", "xy"], ["a", "😀"], ["A", "ab"], ["b", "z"], ["a", "é"], ["ß", "1"]])
EX3 = fmt("2f,3n-", [["r1", "1e2", "9223372036854775807"], ["r2", "100", "9223372036854775806"],
                     ["r3", "-0", "-9223372036854775808"], ["r4", "0.0", "-9223372036854775808"],
                     ["r5", "9007199254740993", "1"], ["r6", "9007199254740992", "2"], ["r7", "-1e400", "0"]])


def public():
    return [
        EX1, EX2, EX3,
        fmt("1s", [["～"], ["😀"], [""], ["z"], ["é"], ["Z"], ["😀a"], ["￿"], [""]]),
        fmt("1n,2s-", [["9007199254740993", "a"], ["9007199254740992", "b"], ["9007199254740993", "c"],
                       ["-9007199254740993", "d"], ["-9223372036854775808", "e"], ["9223372036854775807", "f"],
                       ["9007199254740993", "c"], ["0", "a"]]),
    ]


BIG = [2 ** 63 - 1, -2 ** 63, 2 ** 53, 2 ** 53 + 1, 2 ** 53 + 2, -2 ** 53 - 1, 2 ** 62, -2 ** 62, 2 ** 63 - 2,
       -2 ** 63 + 1, 0, 1, -1, 2 ** 31, -2 ** 31, 2 ** 32 + 1, 10 ** 18]
CHARS = ["a", "b", "A", "B", "z", "Z", "_", " ", "0", "9", "é", "É", "ß", "́", "日", "", "～",
         "￿", "😀", "\U0001d400", "\U0010ffff", "~", "[", "`", "{", "İ", "K", "k"]


def int_val(rng, pool):
    r = rng.random()
    if r < 0.5:
        return rng.choice(pool)
    if r < 0.8:
        v = rng.choice(BIG)
        return v + rng.randint(-2, 2) if -2 ** 63 + 2 <= v <= 2 ** 63 - 3 else v
    return rng.randint(-2 ** 63, 2 ** 63 - 1)


def float_text(rng, pool):
    x = rng.choice(pool)
    if isinstance(x, str):
        return x
    s = rng.choice([repr(float(x)), str(x), "%.3e" % x, "%.20g" % x])
    if s.endswith(".0") and rng.random() < 0.3:
        s = s[:-2]
    return s


def str_val(rng, pool):
    if rng.random() < 0.6:
        s = rng.choice(pool)
    else:
        s = "".join(rng.choice(CHARS[:rng.choice([6, 12, len(CHARS)])]) for _ in range(rng.randint(0, 5)))
    if rng.random() < 0.3:
        s = "".join(c.upper() if c.isascii() and rng.random() < 0.5 else c for c in s)
    return s


def case(rng, n):
    m = rng.randint(2, 6)
    kinds = [rng.choice(["int", "float", "str", "str"]) for _ in range(m)]
    pools = []
    for k in kinds:
        size = rng.choice([2, 3, 5, 20, 1000])
        if k == "int":
            pools.append([int_val(rng, [0]) for _ in range(size)])
        elif k == "float":
            vals = [rng.choice([0, 1, -1, 0.5, 100, 1e2, 2 ** 53, 2 ** 53 + 1, -0.0, 1e300, 1e-300, rng.uniform(-1e6, 1e6),
                                rng.randint(-10, 10) / 4])
                    for _ in range(size)]
            vals += rng.sample(["-0", "0", "1e2", "100.0", "1e400", "-1e400", "1e-400", "-1e-400", "9007199254740993",
                                "+5", ".5", "5.", "0.1", "1E-1", "0.30000000000000004", "0.3"], 4)
            pools.append(vals)
        else:
            pools.append(["".join(rng.choice(CHARS) for _ in range(rng.randint(0, 4))) for _ in range(size)])
    recs = []
    for _ in range(n):
        row = []
        for k, pool in zip(kinds, pools):
            if k == "int":
                row.append(str(int_val(rng, pool)))
            elif k == "float":
                row.append(float_text(rng, pool))
            else:
                row.append(str_val(rng, pool))
        recs.append(row)
    keys = []
    for _ in range(rng.randint(1, 4)):
        c = rng.randrange(m)
        typ = rng.choice({"int": "nnnsf", "float": "ffsl", "str": "ssiil"}[kinds[c]])
        keys.append(f"{c + 1}{typ}{'-' if rng.random() < 0.4 else ''}")
    return fmt(",".join(keys), recs)


def hidden(rng):
    return [case(rng, rng.choice([5, 50, 500, 3000])) for _ in range(40)] + [case(rng, 30000) for _ in range(4)]
