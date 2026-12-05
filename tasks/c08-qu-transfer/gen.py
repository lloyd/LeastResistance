from lr.libs import oracle

FIXTURE = """capacity 100
unit cup volume 250 1
register bank 5000 g
register bin 0 g
register cask 20 l
register jug 2 l
register mug 1 cup
register safe 100 kg sealed
register shelf 3 kg
register tape 30 m
register vault 999999990 g
"""


def solve(case):
    lib = oracle("quant", case["fixtures"]["quant"])
    c = lib.connect()
    out = []
    for n, line in enumerate(case["stdin"].splitlines(), 1):
        done, failed = [], None
        for k, move in enumerate(line.split("; "), 1):
            src, dst, amount, unit = move.split(" ")
            q = lib.Quantity(int(amount), unit)
            try:
                c.qu_withdraw(src, q)
                done.append((src, q, 1))
                c.qu_deposit(dst, q)
                done.append((dst, q, -1))
            except lib.Error as e:
                failed = f"batch {n} failed at move {k}: {e.kind}"
                break
        if failed is None:
            out.append(f"batch {n} ok")
            continue
        for reg, q, undo in reversed(done):
            if undo > 0:
                c.qu_deposit(reg, q)
            else:
                c.qu_withdraw(reg, q)
        out.append(failed)
    after = ""
    while True:
        page = c.qu_registers("", after, 100)
        for reg in page:
            q = c.qu_load(reg)
            out.append(f"{reg} = {q.amount} {q.unit}")
        if len(page) < 100:
            break
        after = page[-1]
    return {"stdout": "".join(x + "\n" for x in out), "state": {"quant": c._dump()}, "calls": {"quant": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"quant": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("bank shelf 1 kg; shelf bin 500 g", "jug mug 1 l", "mug jug 250 ml; jug cask 3 l")),
        _case(_lines("safe bin 1 kg", "bin safe 1 g", "tape bank 1 m", "cask jug 30 l",
                     "bank bin 1 kg; bin ghost 1 kg", "bank bin 2 kg; bin shelf 2 kg; shelf bank 5 kg")),
        _case(_lines("bank bin 2000000000 g", "bank Bin 1 g", "bank bin 1 furlong", "cask jug 1 cl",
                     "cask jug 15 l; jug cask 999999999 ml", "bank vault 1 kg", "bank vault 10 g; vault bank 3 kg")),
        _case(_lines("bin bank 0 g", "bank bank 5 kg", "jug mug 2 l; mug cask 12 cup; cask jug 1 l",
                     "shelf bin 3 kg; bin bank 3000 g; bank tape 1 g")),
        _case(_lines(*[f"bank bin {k} g; bin shelf {k} g" for k in (1000, 7, 2000, 1500, 500)])),
    ]


_NAMES = ["bank", "bin", "cask", "jug", "mug", "safe", "shelf", "tape", "vault", "pot", "tray", "drum", "keg", "box",
          "crate", "vat", "tub", "a1", "z_9"]
_DIMS = {"length": ["m", "km", "cm", "mm", "in", "ft"], "mass": ["g", "kg", "mg"],
         "volume": ["ml", "cl", "l", "cup"], "time": ["s", "min", "h"]}
_SIZE = {"m": 1000, "km": 1000000, "cm": 10, "mm": 1, "in": 25.4, "ft": 304.8, "g": 1000, "kg": 1000000, "mg": 1,
         "ml": 1, "cl": 10, "l": 1000, "cup": 250, "s": 1, "min": 60, "h": 3600}


def _register_amount(rng):
    return rng.choice([0, 5, 20, 100, 250, 1000, 5000, rng.randint(100, 100000), rng.randint(100, 100000), 999999000])


def _move(rng, names, regs):
    src = rng.choice(names)
    if rng.random() < 0.75:
        same = [n for n in names if regs[n][0] == regs[src][0]]
        dst = rng.choice(same)
        unit = max(regs[src][1], regs[dst][1], key=lambda u: _SIZE[u])
        return f"{src} {dst} {rng.choice([1, 1, 2, 3, 5, 10, 20, 50])} {unit}"
    if rng.random() < 0.1:
        src = rng.choice(["ghost", "Bad"])
    dst = rng.choice(names) if rng.random() < 0.95 else rng.choice(["ghost", "Bad"])
    d = regs[src][0] if src in regs and rng.random() < 0.85 else rng.choice(sorted(_DIMS))
    unit = rng.choice(_DIMS[d]) if rng.random() < 0.97 else "furlong"
    amount = rng.choice([1, 1, 2, 3, 5, 10, 25, 100, 250, 500, 1000, rng.randint(1, 5000)])
    if rng.random() < 0.03:
        amount = rng.choice([2000000000, 1000000001])
    return f"{src} {dst} {amount} {unit}"


def hidden(rng):
    cases = []
    for k in range(40):
        many = k >= 34
        names = [f"r{i:03d}" for i in range(rng.randint(100, 260))] if many else rng.sample(_NAMES, rng.randint(3, 12))
        regs = {}
        lines = [f"capacity {300 if many else 100}", "unit cup volume 250 1"]
        for name in sorted(names):
            d = rng.choice(sorted(_DIMS))
            if rng.random() < 0.6 and regs:
                d = rng.choice(list(regs.values()))[0]
            u = rng.choice(_DIMS[d])
            regs[name] = (d, u)
            lines.append(f"register {name} {_register_amount(rng)} {u}" + (" sealed" if rng.random() < 0.08 else ""))
        batches = []
        for _ in range(rng.randint(3, 12 if many else 30)):
            batches.append("; ".join(_move(rng, names, regs) for _ in range(rng.choice([1, 1, 2, 2, 3, 4, 5]))))
        cases.append(_case(_lines(*batches), "".join(x + "\n" for x in lines)))
    return cases
