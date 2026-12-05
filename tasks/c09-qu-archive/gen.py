from lr.libs import oracle

FIXTURE = """capacity 100
register flour 2500 g
register oil 2 l
register salt 30 g
register spare 3 kg sealed
register sugar 400 g
register tank_a 1500 ml
register tank_b 2 l
register tank_c 7 cl
register yeast 7 g
jam salt 1
jam tank_a 3
jam yeast 2
series pantry_log
reading 1 kg
reading 4 kg
"""

ATTEMPTS = 3


def _archive(lib, c, series, unit, reg):
    q = c.qu_load(reg)
    v = c.qu_convert(q, unit, "nearest")
    index = c.qu_record(series, v)
    for attempt in range(ATTEMPTS):
        try:
            c.qu_clear(reg)
            return f"{reg}: archived as {series}[{index}] = {v.amount} {v.unit}"
        except lib.Busy:
            if attempt == ATTEMPTS - 1:
                c.qu_truncate(series, index)
                raise
        except lib.Denied:
            c.qu_truncate(series, index)
            raise
    raise AssertionError("unreachable")


def solve(case):
    lib = oracle("quant", case["fixtures"]["quant"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, series, unit = lines[0].split(" ")
    out = []
    try:
        c.qu_dimension_of(unit)
    except lib.Error as e:
        out.append(f"{unit}: {e.kind}")
        lines = []
    for line in lines[1:]:
        if line.endswith("*"):
            names, after = [], ""
            while True:
                page = c.qu_registers(line[:-1], after, 100)
                names += page
                if len(page) < 100:
                    break
                after = page[-1]
            if not names:
                out.append(f"{line}: none")
        else:
            names = [line]
        for reg in names:
            try:
                out.append(_archive(lib, c, series, unit, reg))
            except lib.Error as e:
                out.append(f"{reg}: {e.kind}")
    if lines:
        try:
            n = c.qu_series_length(series)
        except lib.NotFound:
            n = 0
        out.append(f"{series}: {n} readings")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"quant": c._dump()}, "calls": {"quant": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"quant": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("archive pantry_log kg", "flour", "sugar", "salt", "spare", "yeast")),
        _case(_lines("archive tanks l", "tank*", "oil", "ghost", "Oil", "zz*")),
        _case(_lines("archive pantry_log g", "yeast", "yeast", "tank_a", "sugar", "*")),
        _case(_lines("archive pantry_log l", "oil", "flour", "widget*")),
        _case(_lines("archive anything furlong", "flour", "oil")),
    ]


_DIMS = {"length": ["m", "km", "cm", "mm", "in", "ft"], "mass": ["g", "kg", "mg"],
         "liquid": ["ml", "cl", "l"], "time": ["s", "min", "h", "ms"]}
_STEMS = ["tank", "bin", "jar", "log", "cell", "slot", "box", "run"]


def hidden(rng):
    cases = []
    for k in range(45):
        regs = {}
        lines = ["capacity 200"]
        main_dim = rng.choice(sorted(_DIMS))
        for _ in range(rng.randint(2, 30 if k < 38 else 150)):
            name = f"{rng.choice(_STEMS)}_{rng.randint(0, 99 if k < 38 else 499)}"
            regs[name] = main_dim if rng.random() < 0.85 else rng.choice(sorted(_DIMS))
        jams = []
        for name in sorted(regs):
            d = regs[name]
            amount = rng.choice([0, 1, 2, 5, 15, 25, 150, 1500, 2500, rng.randint(0, 10**6), 10**9])
            lines.append(f"register {name} {amount} {rng.choice(_DIMS[d])}" + (" sealed" if rng.random() < 0.1 else ""))
            if rng.random() < 0.3:
                jams.append(f"jam {name} {rng.choice([1, 1, 2, 2, 3, 4, 5])}")
        lines += jams
        series = rng.choice(["archive", "log_a", "store", "hist"])
        if rng.random() < 0.5:
            d = main_dim if rng.random() < 0.8 else rng.choice(sorted(_DIMS))
            lines.append(f"series {series}")
            lines += [f"reading {rng.randint(0, 99)} {rng.choice(_DIMS[d])}" for _ in range(rng.randint(0, 4))]
        unit = rng.choice(_DIMS[main_dim]) if rng.random() < 0.95 else rng.choice(["furlong", "9x"])
        script = [f"archive {series} {unit}"]
        names = sorted(regs)
        for _ in range(rng.randint(2, 25 if k < 38 else 8)):
            r = rng.random()
            if r < 0.7:
                script.append(rng.choice(names))
            elif r < 0.85:
                script.append(rng.choice(_STEMS + ["tank_1", "z", ""]) + "*")
            else:
                script.append(rng.choice(["ghost", "Bad", "x" * 17, "tank_999"]))
        cases.append(_case(_lines(*script), "".join(x + "\n" for x in lines)))
    return cases
