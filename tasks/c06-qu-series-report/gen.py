from lr.libs import oracle

FIXTURE = """capacity 100
dimension data B
unit KiB data 1024 1
unit hand length 127 1250
series empty
series huge
reading 600000000 m
reading 600000000 m
series laps
reading 400 m
reading 1 km
reading 1200 m
reading 400 m
reading 1 hand
series rain
reading 12 mm
reading 3 cm
reading 7 mm
reading 1 in
series sizes
reading 512 KiB
reading 3000 B
"""


def solve(case):
    lib = oracle("quant", case["fixtures"]["quant"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        name, unit, mode = line.split()
        try:
            rs = []
            while True:
                page = c.qu_readings(name, len(rs), 100)
                rs += page
                if len(page) < 100:
                    break
            if not rs:
                out.append(f"{name}: n=0")
                continue
            total = lo = hi = None
            for r in rs:
                v = c.qu_convert(r, unit, mode)
                if total is None:
                    total, lo, hi = v, r, r
                    continue
                total = c.qu_add(total, v)
                if c.qu_compare(r, lo) < 0:
                    lo = r
                elif c.qu_compare(r, hi) > 0:
                    hi = r
            out.append(f"{name}: n={len(rs)} sum={total.amount} {total.unit} "
                       f"min={lo.amount} {lo.unit} max={hi.amount} {hi.unit}")
        except lib.Error as e:
            out.append(f"{name}: {e.kind}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"quant": c._dump()}, "calls": {"quant": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"quant": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("rain mm floor", "rain cm nearest", "laps km exact", "laps m ceil")),
        _case(_lines("laps m floor", "empty s nearest", "nothing m floor", "sizes B ceil", "sizes KiB floor")),
        _case(_lines("rain kg floor", "laps furlong floor", "laps m round", "Rain mm floor", "huge km floor",
                     "huge mm floor", "laps hand nearest")),
        _case(_lines("rain in floor", "rain in ceil", "rain in nearest", "rain mm exact", "sizes kB floor")),
        _case(_lines("laps yd nearest", "laps ft floor", "huge m floor", "empty m exact", "rain hand ceil")),
    ]


_DIMS = {"length": ["m", "km", "cm", "mm", "in", "ft", "yd"], "mass": ["g", "kg", "mg"],
         "time": ["s", "ms", "min", "h"], "liquid": ["ml", "cl", "l"]}
_EXTRA = [("hand", "length", 127, 1250), ("pace", "length", 3, 4), ("ct", "mass", 1, 5), ("cup", "liquid", 250, 1),
          ("tick", "time", 1, 60), ("wk", "time", 7, 1), ("st", "mass", 6350, 1), ("gill", "liquid", 142, 1)]
_NAMES = ["rain", "laps", "temps", "loads", "runs", "pours", "waits", "tides", "x1", "log_2", "a"]
_MODES = ["floor", "ceil", "nearest", "exact"]


def _amount(rng):
    r = rng.random()
    if r < 0.75:
        return rng.randint(0, 2000)
    if r < 0.995:
        return rng.randint(-50000, 50000)
    return rng.choice([10**9, -10**9, rng.randint(10**8, 10**9)])


# Every library call rewrites the state file, which costs milliseconds on a
# busy grader; the caps keep the slowest reference well inside the run
# timeout.
_CALL_CAP = 800
_COST_CAP = 200_000


def _build(rng, k):
    extra = rng.sample(_EXTRA, rng.randint(0, 5))
    units = {d: list(u) for d, u in _DIMS.items()}
    for name, d, _, _ in extra:
        units[d].append(name)
    lines = ["capacity 100"]
    lines += sorted(f"unit {n} {d} {a} {b}" for n, d, a, b in extra)
    series, sizes = {}, {}
    for name in sorted(rng.sample(_NAMES, rng.randint(1, 5))):
        d = rng.choice(sorted(units))
        size = rng.choice([0, 1, 2, rng.randint(3, 30), rng.randint(3, 30), 99, 100, 101, rng.randint(150, 220)])
        if k >= 30:
            size = rng.randint(201, 240) if not series else rng.randint(0, 20)
        pool = rng.sample(units[d], rng.randint(1, len(units[d])))
        lines.append(f"series {name}")
        lines += [f"reading {_amount(rng)} {rng.choice(pool)}" for _ in range(size)]
        series[name], sizes[name] = d, size
    every = [u for v in units.values() for u in v]
    queries, calls = [], 0
    for _ in range(rng.randint(2, 12 if k < 20 else 4) if k < 30 else rng.randint(1, 2)):
        r = rng.random()
        if k >= 30 and r < 0.6:
            name = next(iter(series))
        else:
            name = rng.choice(sorted(series)) if r < 0.85 else rng.choice(["nope", "Bad", "zz9"])
        if name in series and rng.random() < 0.8:
            unit = rng.choice(units[series[name]])
        else:
            unit = rng.choice(every + ["furlong", "Xyz", "9m"])
        mode = rng.choice(_MODES) if rng.random() < 0.95 else rng.choice(["round", "trunc"])
        queries.append(f"{name} {unit} {mode}")
        calls += 3 * sizes.get(name, 0) + 2
    return queries, lines, calls, calls * sum(sizes.values())


def hidden(rng):
    cases = []
    for k in range(40):
        while True:
            queries, lines, calls, cost = _build(rng, k)
            if calls <= _CALL_CAP and cost <= _COST_CAP:
                break
        cases.append(_case(_lines(*queries), "".join(x + "\n" for x in lines)))
    return cases
