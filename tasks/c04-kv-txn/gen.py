from lr.libs import oracle

FIXTURE = """tape cash
put alice 100
put bob 50
put carol 0
put bob 45
tape stock
put apple 12
put pear 4
del apple
put fig 9
tape audit
"""


class _Fail(Exception):
    def __init__(self, kind):
        self.kind = kind


def _group(lib, c, ops):
    marks, written = [], 0

    def mark(*tapes):
        for t in tapes:
            if t not in [m[0] for m in marks]:
                marks.append((t, c.mark(t)))

    for n, f in enumerate(ops, 1):
        try:
            try:
                if f[0] == "set":
                    mark(f[1])
                    c.put(f[1], f[2], int(f[3]))
                    written += 1
                elif f[0] == "del":
                    mark(f[1])
                    c.remove(f[1], f[2])
                    written += 1
                elif f[0] == "add":
                    mark(f[1])
                    c.put(f[1], f[2], c.get(f[1], f[2]) + int(f[3]))
                    written += 1
                elif f[0] == "move":
                    mark(f[1], f[2])
                    v = c.get(f[1], f[3])
                    c.put(f[2], f[3], v)
                    written += 1
                    c.remove(f[1], f[3])
                    written += 1
                elif f[0] == "expect":
                    if c.get(f[1], f[2]) != int(f[3]):
                        raise _Fail("mismatch")
                elif f[0] == "abort":
                    raise _Fail("aborted")
            except lib.Error as e:
                raise _Fail(e.kind) from e
        except _Fail as e:
            for t, m in marks:
                c.rewind(t, m)
            return f"failed {n} {e.kind} undone {written}"
    return f"ok {written}"


def solve(case):
    lib = oracle("kvtape", case["fixtures"]["kvtape"])
    c = lib.connect()
    out, label, ops = [], None, []
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        if label is not None:
            if f[0] == "end":
                out.append(f"{label} {_group(lib, c, ops)}")
                label = None
            else:
                ops.append(f)
        elif f[0] == "begin":
            label, ops = f[1], []
        else:
            try:
                if f[0] == "check":
                    r = c.records(f[1])
                    out.append(f"{f[1]} records {r} live {c.size(f[1])}")
                elif f[0] == "compact":
                    out.append(f"{f[1]} dropped {c.compact(f[1])}")
            except lib.NotFound:
                out.append(f"{f[1]} missing")
            except lib.Invalid:
                out.append(f"{f[1]} invalid")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"kvtape": c._dump()}, "calls": {"kvtape": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"kvtape": fixture}}


def _lines(*xs):
    return "".join(x + "\n" for x in xs)


def public():
    return [
        _case(_lines("begin pay", "add cash alice -30", "add cash bob 30", "set audit pay.1 30", "end",
                     "check cash", "check audit")),
        _case(_lines("begin sell", "move stock cash fig", "set audit sold.fig 9", "expect cash fig 8", "set audit x 1",
                     "end", "begin bad", "set audit ok 1", "del stock apple", "end", "check stock", "check audit")),
        _case(_lines("begin ship", "add cash bob 1", "move stock vault pear", "end", "begin huge",
                     "add cash alice 9007199254740891", "add cash alice 1", "end", "check cash", "compact cash",
                     "check cash", "check vault")),
        _case(_lines("begin empty", "end", "begin stop", "set audit a 1", "set audit b 2", "abort", "set audit c 3",
                     "end", "begin keys", "set audit Bad 1", "end", "begin names", "set Audit k 1", "end",
                     "check audit", "check Nope")),
        _case(_lines("begin a", "del cash carol", "set cash carol 5", "set cash dave 7", "end", "begin b",
                     "move cash cash dave", "expect cash dave 7", "end", "compact cash", "check cash",
                     "begin c", "add stock pear -4", "move stock stock pear", "end", "check stock")),
    ]


_WORDS = ["apple", "bolt", "cedar", "dune", "ember", "fjord", "gale", "heron", "iris", "jade"]
_TAPES = ["cash", "stock", "audit", "ledger", "spare", "log"]
_BIG = 2**53


def _fixture(rng, names):
    out, live = [], {}
    for name in names:
        out.append(f"tape {name}")
        live[name] = {}
        for _ in range(rng.choice([0, rng.randint(1, 12), rng.randint(20, 60)])):
            k = f"{rng.choice(_WORDS)}.{rng.randrange(8)}"
            if k in live[name] and rng.random() < 0.25:
                out.append(f"del {k}")
                del live[name][k]
            else:
                v = rng.randint(-100, 100) if rng.random() < 0.9 else _BIG - rng.randint(1, 200)
                out.append(f"put {k} {v}")
                live[name][k] = v
    return "".join(x + "\n" for x in out), live


def _op(rng, names, live):
    tape = rng.choice(names) if rng.random() < 0.94 else rng.choice(["vault", "Bad", "x" * 17])
    keys = sorted(live.get(tape, {}))
    key = rng.choice(keys) if keys and rng.random() < 0.85 else f"{rng.choice(_WORDS)}.{rng.randrange(8)}"
    if rng.random() < 0.03:
        key = rng.choice(["Key", "a b"[:1] + "!", "k" * 33])
    r = rng.random()
    if r < 0.25:
        v = rng.randint(-100, 100) if rng.random() < 0.92 else rng.choice([_BIG - 1, _BIG, -_BIG, _BIG + 7, -_BIG + 1])
        live.setdefault(tape, {})[key] = v
        return f"set {tape} {key} {v}"
    if r < 0.4:
        live.get(tape, {}).pop(key, None)
        return f"del {tape} {key}"
    if r < 0.6:
        d = rng.randint(-50, 50) if rng.random() < 0.9 else rng.randint(_BIG - 300, _BIG - 1)
        return f"add {tape} {key} {d}"
    if r < 0.75:
        dst = rng.choice(names) if rng.random() < 0.9 else rng.choice([tape, "vault"])
        if key in live.get(tape, {}):
            live.setdefault(dst, {})[key] = live[tape].pop(key)
        return f"move {tape} {dst} {key}"
    if r < 0.95:
        v = live.get(tape, {}).get(key, rng.randint(-100, 100))
        if rng.random() < 0.3:
            v += rng.choice([-1, 1])
        return f"expect {tape} {key} {v}"
    return "abort"


def hidden(rng):
    cases = []
    for n in range(45):
        names = rng.sample(_TAPES, rng.randint(2, 4))
        fixture, live = _fixture(rng, names)
        lines = []
        for g in range(rng.randint(2, 6 if n < 30 else 40)):
            if rng.random() < 0.3:
                lines.append(f"{rng.choice(['check', 'check', 'compact'])} {rng.choice(names + ['vault', 'Bad'])}")
            lines.append(f"begin g{g}")
            lines += [_op(rng, names, live) for _ in range(rng.choice([0, 1, 2, 3, 4, 6, 10]))]
            lines.append("end")
        lines += [f"check {t}" for t in names]
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
