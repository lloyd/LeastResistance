from lr.libs import oracle

FIXTURE = """capacity 6
dimension data B
unit KiB data 1024 1
unit cup volume 250 1
register flour 1500 g
register jar 2 l
register milk 750 ml
register rope 12 m
register spare 3 kg sealed
series stock
reading 5 cup
"""


def _fmt(q):
    return f"{q.amount} {q.unit}"


def _run(lib, c, f):
    cmd = f[0]
    if cmd in ("set", "add", "sub"):
        reg, q = f[1], c.qu_parse(f"{f[2]} {f[3]}")
        if cmd == "set":
            c.qu_store(reg, q)
            return f"{reg} = {_fmt(q)}"
        if cmd == "sub":
            return f"{reg} = {_fmt(c.qu_withdraw(reg, q))}"
        try:
            return f"{reg} = {_fmt(c.qu_deposit(reg, q))}"
        except lib.NotFound:
            c.qu_store(reg, q)
            return f"{reg} = {_fmt(q)}"
    if cmd == "in":
        return f"{f[1]} = {_fmt(c.qu_rebase(f[1], f[2], f[3]))}"
    if cmd == "scale":
        q = c.qu_scale(c.qu_load(f[1]), int(f[2]), int(f[3]), f[4])
        c.qu_store(f[1], q)
        return f"{f[1]} = {_fmt(q)}"
    if cmd == "drop":
        c.qu_clear(f[1])
        return f"{f[1]} dropped"
    if cmd == "seal":
        c.qu_seal(f[1])
        return f"{f[1]} sealed"
    if cmd == "unseal":
        c.qu_unseal(f[1])
        return f"{f[1]} unsealed"
    if cmd == "unit":
        c.qu_define_unit(f[1], f[4], int(f[2]), int(f[3]))
        n, d = c.qu_factor(f[1])
        base = c.qu_base_unit(c.qu_dimension_of(f[1]))
        return f"{f[1]} = {n}/{d} {base}"
    if cmd == "dim":
        c.qu_define_dimension(f[1], f[2])
        return f"{f[1]} base {f[2]}"
    if cmd == "forget":
        c.qu_remove_unit(f[1])
        return f"{f[1]} forgotten"
    if cmd == "total":
        total, n, after = c.qu_make(0, f[1]), 0, ""
        while True:
            page = c.qu_registers("", after, 100)
            for reg in page:
                try:
                    v = c.qu_convert(c.qu_load(reg), f[1], "nearest")
                except lib.Mismatch:
                    continue
                total = c.qu_add(total, v)
                n += 1
            if len(page) < 100:
                break
            after = page[-1]
        return f"total {_fmt(total)} over {n} registers"
    if cmd == "dims":
        return "\n".join(f"{d} {c.qu_base_unit(d)} {len(c.qu_units(d))}" for d in c.qu_dimensions())
    raise ValueError(cmd)


def solve(case):
    lib = oracle("quant", case["fixtures"]["quant"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        try:
            out.append(_run(lib, c, line.split(" ")))
        except lib.Error as e:
            out.append(e.kind)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"quant": c._dump()}, "calls": {"quant": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"quant": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("add flour 500 g", "add sugar 2 kg", "sub milk 1 l", "sub milk 1 cup", "in jar cup nearest",
                     "set spare 1 kg", "total g")),
        _case(_lines("unit tbsp 15 1 ml", "unit pinch 1 3 tbsp", "unit huge 10000 1 km", "dim money cent",
                     "unit eur 100 1 cent", "set wallet 250 eur", "add wallet 5 cent", "in wallet cent exact",
                     "add wallet 5 cent", "set extra 1 eur", "forget eur", "forget cent", "forget cup", "dims")),
        _case(_lines("scale rope 3 2 floor", "scale rope 1 7 nearest", "scale rope 1 0 floor", "drop rope",
                     "drop rope", "seal flour", "seal flour", "unseal spare", "set spare 1 kg", "add Rope 1 m",
                     "set mix 5 parsec", "sub flour 5 m")),
        _case(_lines("total ml", "total cup", "total KiB", "add jar 1 cup", "in jar cl exact", "in jar KiB floor",
                     "total cl", "total furlong", "total 9x", "add milk 999999999 l", "scale milk 10000 1 ceil")),
        _case(_lines("dims", "dim data b", "dim money KiB", "dim Money cash", "unit B 1 1 B", "unit x 0 1 m",
                     "unit qq 3 4 nope", "drop spare", "in rope ft floor", "in rope hand floor", "in rope km ceil",
                     "set n1 0 m", "set n2 0 m", "total m")),
    ]


_REGS = ["flour", "jar", "milk", "rope", "spare", "salt", "oil", "tank", "cable", "clock", "wait", "disk", "a1", "b_2"]
_BUILTIN = {"length": ["m", "km", "cm", "mm", "in", "ft", "yd"], "mass": ["g", "kg", "mg"],
            "time": ["s", "ms", "min", "h"], "volume": ["ml", "cl", "l"]}
_NEW_UNITS = ["tbsp", "pinch", "furl", "span", "stone", "tock", "jug", "drop", "Mb", "pt", "bar", "ell"]
_NEW_DIMS = [("money", "cent"), ("data", "B"), ("count", "pc"), ("angle", "deg")]
_MODES = ["floor", "ceil", "nearest", "exact"]


def _fixture(rng):
    units = {d: list(u) for d, u in _BUILTIN.items()}
    lines = [f"capacity {rng.choice([3, 5, 6, 8, 10, 100])}"]
    defs = []
    for d, b in rng.sample(_NEW_DIMS, rng.randint(0, 2)):
        lines.append(f"dimension {d} {b}")
        units[d] = [b]
    for name in rng.sample(["cup", "KiB", "hand", "ct", "wk"], rng.randint(0, 4)):
        d, n, m = {"cup": ("volume", 250, 1), "KiB": ("data", 1024, 1), "hand": ("length", 127, 1250),
                   "ct": ("mass", 1, 5), "wk": ("time", 604800, 1)}[name]
        if d not in units or n > 10000:
            continue
        units[d].append(name)
        defs.append(f"unit {name} {d} {n} {m}")
    lines += sorted(defs)
    regs = {}
    for r in sorted(rng.sample(_REGS, rng.randint(0, 7))):
        d = rng.choice(sorted(units))
        u = rng.choice(units[d])
        regs[r] = d
        lines.append(f"register {r} {rng.choice([0, 1, 2, 5, 12, 100, 750, 1500, rng.randint(0, 10**6)])} {u}"
                     + (" sealed" if rng.random() < 0.12 else ""))
    if rng.random() < 0.5 and units:
        d = rng.choice(sorted(units))
        lines.append("series stock")
        lines += [f"reading {rng.randint(0, 50)} {rng.choice(units[d])}" for _ in range(rng.randint(1, 3))]
    return "".join(x + "\n" for x in lines), units, regs


def _text(rng, units, dim=None):
    every = units[dim] if dim in units and rng.random() < 0.75 else [u for v in units.values() for u in v]
    r = rng.random()
    if r < 0.05:
        return rng.choice(["05 m", "5.5 g", "x kg", "1 Km", "5 lightyear", "-0 s", "1000000001 mm", "1 KILO"])
    amount = rng.choice([0, 1, 2, 3, 5, 10, 12, 100, 250, 500, 1000, rng.randint(-50, 5000), 999999999])
    return f"{amount} {rng.choice(every)}"


def hidden(rng):
    cases = []
    for _ in range(50):
        fixture, units, regs = _fixture(rng)
        names = list(regs) + rng.sample(_REGS, 3)
        lines = []
        for _ in range(rng.randint(5, 45)):
            every = [u for v in units.values() for u in v]
            op = rng.choices(["set", "add", "sub", "in", "scale", "drop", "seal", "unseal", "unit", "dim", "forget",
                              "total", "dims"], [10, 14, 10, 8, 5, 4, 3, 3, 5, 2, 3, 4, 1])[0]
            reg = rng.choice(names) if rng.random() < 0.97 else rng.choice(["Bad", "9a", "x" * 17])
            if op in ("set", "add", "sub"):
                text = _text(rng, units, regs.get(reg))
                lines.append(f"{op} {reg} {text}")
                if op == "set" or reg not in regs:
                    regs[reg] = next((d for d, v in units.items() if text.split()[1] in v), regs.get(reg))
            elif op == "in":
                pool = units[regs[reg]] if regs.get(reg) in units and rng.random() < 0.75 else every + ["furlong"]
                mode = rng.choice(_MODES) if rng.random() < 0.95 else "round"
                lines.append(f"in {reg} {rng.choice(pool)} {mode}")
            elif op == "scale":
                lines.append(f"scale {reg} {rng.choice([-3, -1, 0, 1, 2, 3, 7, 10, 10000, 10001])} "
                             f"{rng.choice([1, 2, 3, 4, 7, 100, 0, 10001])} {rng.choice(_MODES)}")
            elif op in ("drop", "seal", "unseal"):
                lines.append(f"{op} {reg}")
            elif op == "unit":
                name = rng.choice(_NEW_UNITS + every[:3] + ["9z"])
                base = rng.choice(every + ["nope"])
                n, m = rng.choice([(1, 1), (15, 1), (1, 3), (5, 4), (1000, 1), (1, 1000), (3600, 1), (0, 1), (10001, 1)])
                lines.append(f"unit {name} {n} {m} {base}")
                if 1 <= n <= 10000 and 1 <= m <= 10000:
                    d = next((d for d, v in units.items() if base in v), None)
                    if d and not any(name in v for v in units.values()) and name != "9z":
                        units[d].append(name)
            elif op == "dim":
                d, b = rng.choice(_NEW_DIMS + [("Money", "x"), ("length", "q")])
                lines.append(f"dim {d} {b}")
                if d not in units and not any(b in v for v in units.values()) and d.islower():
                    units[d] = [b]
            elif op == "forget":
                lines.append(f"forget {rng.choice(every + ['nope'])}")
            elif op == "total":
                lines.append(f"total {rng.choice(every + ['nope'])}")
            else:
                lines.append("dims")
        cases.append(_case(_lines(*lines), fixture))
    return cases
