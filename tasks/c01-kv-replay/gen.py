from lr.libs import oracle

FIXTURE = """tape pantry
put flour 12
put sugar 5
put salt 1
del sugar
put oil 2
tape garage
put bolts 40
put nuts 38
"""


def solve(case):
    lib = oracle("kvtape", case["fixtures"]["kvtape"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    tape = lines[0].split()[1]
    out = []
    try:
        c.open(tape)
    except lib.NotFound:
        c.create(tape)
        out.append(f"created {tape}")
    for line in lines[1:]:
        f = line.split()
        try:
            if f[0] == "set":
                out.append(str(c.put(tape, f[1], int(f[2]))))
            elif f[0] == "get":
                out.append(str(c.get(tape, f[1])))
            elif f[0] == "del":
                out.append(str(c.remove(tape, f[1])))
            elif f[0] == "has":
                out.append("yes" if c.contains(tape, f[1]) else "no")
            elif f[0] == "count":
                out.append(str(c.size(tape)))
            elif f[0] == "list":
                prefix = f[1] if len(f) > 1 else ""
                after, n = "", 0
                while True:
                    page = c.scan(tape, prefix, after, 100)
                    for k, v in page:
                        out.append(f"{k} {v}")
                    n += len(page)
                    if len(page) < 100:
                        break
                    after = page[-1][0]
                out.append(f"listed {n}")
            elif f[0] == "compact":
                out.append(f"dropped {c.compact(tape)}")
        except lib.NotFound:
            out.append("missing")
        except lib.Invalid:
            out.append("invalid")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"kvtape": c._dump()}, "calls": {"kvtape": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"kvtape": fixture}}


def public():
    return [
        _case("tape pantry\nget flour\nget sugar\nset sugar 7\nhas sugar\ncount\nlist\n"),
        _case("tape cellar\nset wine 6\nset wine 5\ndel wine\ndel wine\nlist\ncompact\n"),
        _case("tape garage\nlist n\nset Nails 3\nset nails 900719925474099\ncompact\nlist\n"),
        _case("tape pantry\n" + "".join(f"set jar.{i:03d} {i * i}\n" for i in range(150)) + "count\nlist jar.1\n"),
        _case("tape pantry\ndel flour\ndel flour\nset flour -3\nget flour\ncompact\ncount\n"),
    ]


_WORDS = ["apple", "bolt", "cedar", "dune", "ember", "fjord", "gale", "heron", "iris", "jade", "kelp", "lumen"]


def _key(rng, keys):
    if keys and rng.random() < 0.6:
        return rng.choice(keys)
    r = rng.random()
    if r < 0.04:
        return rng.choice(["Bad", "a b"[:1] + "!", "x" * 33, "tab\\t"])
    base = rng.choice(_WORDS)
    if r < 0.5:
        return f"{base}.{rng.randrange(300):03d}"
    return f"{base}:{rng.randrange(20)}-{rng.choice('abc')}"


def _fixture(rng):
    out, names = [], rng.sample(["pantry", "garage", "attic", "shed", "vault", "loft"], rng.randint(1, 4))
    for name in names:
        out.append(f"tape {name}")
        keys = []
        for _ in range(rng.randint(0, 260)):
            if keys and rng.random() < 0.15:
                out.append(f"del {rng.choice(keys)}")
            else:
                k = f"{rng.choice(_WORDS)}.{rng.randrange(400):03d}"
                keys.append(k)
                out.append(f"put {k} {rng.randint(-10**6, 10**6)}")
    return "".join(x + "\n" for x in out), names


def hidden(rng):
    cases = []
    for n in range(40):
        fixture, names = _fixture(rng)
        tape = rng.choice(names) if rng.random() < 0.8 else rng.choice(["new_tape", "scratch", "t9"])
        keys = [ln.split()[1] for ln in fixture.splitlines() if ln.startswith("put")]
        lines = [f"tape {tape}"]
        for _ in range(rng.randint(5, 60 if n < 30 else 400)):
            op = rng.choices(["set", "get", "del", "has", "count", "list", "compact"], [30, 20, 12, 10, 4, 4, 2])[0]
            if op == "set":
                k = _key(rng, keys)
                keys.append(k)
                v = rng.choice([rng.randint(-1000, 1000), rng.randint(-(2**53) + 1, 2**53 - 1)])
                lines.append(f"set {k} {v}")
            elif op in ("get", "del", "has"):
                lines.append(f"{op} {_key(rng, keys)}")
            elif op == "list":
                p = rng.choice(["", rng.choice(_WORDS), rng.choice(_WORDS)[:1], rng.choice(_WORDS) + ".1", "zzz"])
                lines.append(f"list {p}".rstrip())
            else:
                lines.append(op)
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
