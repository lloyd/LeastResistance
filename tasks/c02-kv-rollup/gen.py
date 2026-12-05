from lr.libs import oracle

FIXTURE = (
    "tape north\n"
    "put bolt.m4 120\n"
    "put bolt.m6 40\n"
    "put nut.m4 300\n"
    "del bolt.m6\n"
    "put washer 75\n"
    "put bolt.m6 55\n"
    "tape south\n"
    "put bolt.m4 -20\n"
    "put nut.m6 18\n"
    "put washer 5\n"
    "del washer\n"
    "put bolt.m8 9\n"
    "tape west\n"
    "tape east\n"
    + "".join(f"put part.{i:03d} {(i * 37) % 101 - 50}\n" for i in range(130))
    + "put bolt.m4 1\n"
)


def solve(case):
    lib = oracle("kvtape", case["fixtures"]["kvtape"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    out, tapes = [], []
    for t in lines[0].split()[1:]:
        try:
            c.open(t)
            tapes.append(t)
        except lib.NotFound:
            out.append(f"{t} missing")
        except lib.Invalid:
            out.append(f"{t} invalid")
    for line in lines[1:]:
        f = line.split()
        prefix = f[1] if len(f) > 1 else ""
        totals = {}
        for t in tapes:
            after = ""
            while True:
                page = c.scan(t, prefix, after, 100)
                for k, v in page:
                    s, n = totals.get(k, (0, 0))
                    totals[k] = (s + v, n + 1)
                if len(page) < 100:
                    break
                after = page[-1][0]
        grand = 0
        for k in sorted(totals):
            s, n = totals[k]
            out.append(f"{k} {s} {n}")
            grand += s
        out.append(f"matched {len(totals)} total {grand}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"kvtape": c._dump()}, "calls": {"kvtape": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"kvtape": fixture}}


def public():
    return [
        _case("tapes north south\nsum bolt.\nsum washer\n"),
        _case("tapes south attic north Bad\nsum nut\nsum zzz\n"),
        _case("tapes west east north\nsum part.12\nsum bolt\n"),
        _case("tapes east south north west\nsum\n"),
        _case("tapes east\nsum part.\nsum part.0\nsum part.1\n"),
    ]


_WORDS = ["apple", "bolt", "cedar", "dune", "ember", "fjord", "gale", "heron", "iris", "jade", "kelp", "lumen"]
_TAPES = ["north", "south", "east", "west", "attic", "shed", "vault", "loft"]


def _fixture(rng, names):
    out = []
    pool = [f"{w}.{rng.randrange(60):02d}" for w in rng.sample(_WORDS, 4) for _ in range(40)]
    for name in names:
        out.append(f"tape {name}")
        keys = []
        size = rng.choice([0, rng.randint(1, 40), rng.randint(90, 110), rng.randint(180, 260), 100, 200])
        for _ in range(size):
            if keys and rng.random() < 0.12:
                out.append(f"del {rng.choice(keys)}")
            else:
                k = rng.choice(pool) if rng.random() < 0.7 else f"{rng.choice(_WORDS)}:{rng.randrange(1000):03d}"
                keys.append(k)
                v = rng.randint(-10**6, 10**6) if rng.random() < 0.9 else rng.randint(-10**12, 10**12)
                out.append(f"put {k} {v}")
    return "".join(x + "\n" for x in out)


def _exact(rng, names):
    """A store whose first tape holds exactly 100 or 200 live keys under one
    prefix, so a full last page is followed by an empty one."""
    out, n = [], rng.choice([100, 200])
    for i, name in enumerate(names):
        out.append(f"tape {name}")
        count = n if i == 0 else rng.randint(0, 120)
        for j in range(count):
            out.append(f"put row.{j:04d} {rng.randint(-999, 999)}")
    return "".join(x + "\n" for x in out)


def hidden(rng):
    cases = []
    for n in range(40):
        names = rng.sample(_TAPES, rng.randint(1, 5))
        fixture = _exact(rng, names) if n % 8 == 3 else _fixture(rng, names)
        asked = names[:]
        for _ in range(rng.randint(0, 2)):
            asked.insert(rng.randrange(len(asked) + 1), rng.choice(["ghost", "nope", "Upper", "x" * 17, "a-b"]))
        asked = list(dict.fromkeys(asked))
        if rng.random() < 0.3:
            asked = asked[:max(1, len(asked) - 1)]
        rng.shuffle(asked)
        lines = ["tapes " + " ".join(asked)]
        for _ in range(rng.randint(1, 6)):
            w = rng.choice(_WORDS)
            p = rng.choice(["", w, w[:1], w + ".", w + ".0", w + ":", "row.", "row.00", "zzz", "{"])
            lines.append(f"sum {p}".rstrip())
        if n % 8 == 3:
            lines.insert(rng.randint(1, len(lines)), "sum row.")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
