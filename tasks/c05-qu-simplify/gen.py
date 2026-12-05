from functools import cmp_to_key

from lr.libs import oracle

FIXTURE = """capacity 100
dimension data B
unit KiB data 1024 1
unit cup volume 250 1
unit ct mass 1 5
unit dm length 1 10
unit hand length 127 1250
unit kB data 1000 1
unit meter length 1 1
"""


def _order(fa, fb):
    """Larger factor first; equal factors by name, done by the caller's stable sort."""
    x, y = fa[0] * fb[1], fb[0] * fa[1]
    return (x < y) - (x > y)


def solve(case):
    lib = oracle("quant", case["fixtures"]["quant"])
    c = lib.connect()
    dim_of, factor, ranked = {}, {}, {}
    out = []
    for line in case["stdin"].split("\n")[:-1]:
        try:
            q = c.qu_parse(line)
        except lib.Invalid:
            out.append("invalid")
            continue
        except lib.NotFound:
            out.append("unknown")
            continue
        if q.unit not in dim_of:
            dim_of[q.unit] = c.qu_dimension_of(q.unit)
        d = dim_of[q.unit]
        if d not in ranked:
            names = c.qu_units(d)
            for n in names:
                if n not in factor:
                    factor[n] = c.qu_factor(n)
            ranked[d] = sorted(sorted(names), key=cmp_to_key(lambda a, b: _order(factor[a], factor[b])))
        for cand in ranked[d]:
            try:
                r = c.qu_convert(q, cand, "exact")
            except lib.Inexact:
                continue
            out.append(f"{r.amount} {r.unit}")
            break
    return {"stdout": "".join(x + "\n" for x in out), "state": {"quant": c._dump()}, "calls": {"quant": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"quant": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("3000 mm", "1500 m", "36 in", "5 meter", "-7200 s", "0 cl")),
        _case(_lines("4096 KiB", "8000 B", "250 ml", "5 furlong", "12 m ", "007 m", "-0 kg")),
        _case(_lines("1000000000 mg", "1250 hand", "125 dm", "3 ft", "ten m", "60000 ms")),
        _case(_lines(*[f"{n} {u}" for n in (1, 12, 100, 1000, 3600, 86400) for u in ("s", "ms", "min", "mm", "g")])),
        _case(_lines("2 cup", "4 cup", "1000 ct", "5 ct", "-2500 mg", "1 KiB", "1024000 B", "2048 kB")),
    ]


_UNIT_NAMES = ["pace", "rod", "span", "cubit", "chain", "link", "stone", "dram", "grain", "tick", "beat",
               "shot", "pint", "gill", "Mx", "Qq", "ZZ", "nib", "bit", "word", "page", "blk", "u1", "Rk_2"]
_DIM_NAMES = ["data", "count", "angle", "charge", "money", "light"]
_BUILTIN = {"length": "m", "mass": "g", "time": "s", "volume": "ml"}
_BUILTIN_UNITS = {"length": ["m", "km", "cm", "mm", "in", "ft", "yd"], "mass": ["g", "kg", "mg"],
                  "time": ["s", "ms", "min", "h"], "volume": ["ml", "cl", "l"]}


def _fraction(rng):
    while True:
        n, m = rng.choice([1, 1, 2, 3, 5, 10, 12, 60, 100, 127, 250, 1000, 1024, 7, 9]), rng.choice([1, 1, 1, 2, 3, 4, 10, 100, 1000, 8])
        a, b = n, m
        while b:
            a, b = b, a % b
        n, m = n // a, m // a
        if n <= 10000 and m <= 10000:
            return n, m


def _fixture(rng):
    """Random user dimensions and units, with some units equal in size to another."""
    lines, dims, units = ["capacity 100"], dict(_BUILTIN), {d: list(u) for d, u in _BUILTIN_UNITS.items()}
    for d in rng.sample(_DIM_NAMES, rng.randint(0, 2)):
        base = rng.choice(["B", "u", "pc", "deg", "C0", "cd"])
        if any(base in v for v in units.values()):
            continue
        dims[d] = base
        units[d] = [base]
        lines.append(f"dimension {d} {base}")
    defs = []
    for name in rng.sample(_UNIT_NAMES, rng.randint(2, 10)):
        if any(name in v for v in units.values()):
            continue
        d = rng.choice(sorted(dims))
        n, m = (1, 1) if rng.random() < 0.15 else _fraction(rng)
        units[d].append(name)
        defs.append(f"unit {name} {d} {n} {m}")
    lines += sorted(defs)
    return "".join(x + "\n" for x in lines), units


def _amount(rng):
    r = rng.random()
    if r < 0.3:
        return rng.choice([0, 1, 2, 10, 12, 60, 100, 127, 250, 1000, 1024, 3600, 5000])
    if r < 0.6:
        return rng.choice([1, 2, 3, 5, 12, 25, 36, 60, 127, 381]) * rng.choice([1, 10, 100, 1000, 1024, 1250, 3600, 5000])
    if r < 0.9:
        return rng.randint(-10**6, 10**6)
    return rng.choice([10**9, -10**9, 999999999, 1000000001])


def _junk(rng, units):
    return rng.choice([" 5 m", "5 m ", "5  m", "05 m", "+5 m", "5m", "1e3 m", "5 9m", "- 5 m", "5 m/s", "x",
                       "12345678901 m", "-", "0", f"{rng.randint(1, 99)} {rng.choice(['Zork', 'fur', 'KM', 'q_q'])}",
                       "3 abcdefghi"])


def hidden(rng):
    cases = []
    for k in range(45):
        fixture, units = _fixture(rng)
        everything = [u for v in units.values() for u in v]
        lines = []
        for _ in range(rng.randint(3, 40 if k < 35 else 300)):
            if rng.random() < 0.12:
                lines.append(_junk(rng, units))
            else:
                lines.append(f"{_amount(rng)} {rng.choice(everything)}")
        cases.append(_case(_lines(*lines), fixture))
    return cases
