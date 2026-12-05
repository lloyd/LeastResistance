from lr.libs import oracle

FIXTURE = (
    "tape main\n"
    "put apple 5\n"
    "put pear 3\n"
    "put plum 10\n"
    "del pear\n"
    "put fig 7\n"
    "put kiwi 2\n"
    "put apple 6\n"
    "put cap.top 5\n"
    "tape branch\n"
    "put apple 8\n"
    "put fig 7\n"
    "put pear 4\n"
    "put quince 1\n"
    "put plum -10\n"
    "tape stage\n"
    "put plum 9007199254740000\n"
    "put cap.top 9007199254740990\n"
    "tape bulk\n"
    + "".join(f"put item.{i:03d} {i % 7}\n" for i in range(140))
)

RULES = ("keep", "take", "sum", "max")


def _read(c, tape, prefix):
    rows, after = [], ""
    while True:
        page = c.scan(tape, prefix, after, 100)
        rows += page
        if len(page) < 100:
            return rows
        after = page[-1][0]


def _job(lib, c, line):
    f = line.split()
    cmd, src, dst, rule = f[:4]
    prefix = f[4] if len(f) > 4 else ""
    out = []
    try:
        rows = _read(c, src, prefix)
    except lib.NotFound:
        return [f"{src} missing"]
    except lib.Invalid:
        return [f"{src} invalid"]
    try:
        have = dict(_read(c, dst, prefix))
    except lib.NotFound:
        c.create(dst)
        out.append(f"created {dst}")
        have = {}
    except lib.Invalid:
        return [f"{dst} invalid"]
    added = updated = same = 0
    taken = []
    for k, v in rows:
        if k not in have:
            c.put(dst, k, v)
            added += 1
            taken.append(k)
            continue
        cur = have[k]
        new = {"keep": cur, "take": v, "sum": cur + v, "max": max(cur, v)}[rule]
        if new == cur:
            same += 1
            taken.append(k)
            continue
        try:
            c.put(dst, k, new)
        except lib.Invalid:
            continue
        updated += 1
        taken.append(k)
    dropped = c.compact(dst) if added + updated else 0
    text = f"{cmd} {src} {dst} added {added} updated {updated} unchanged {same} rejected {len(rows) - len(taken)} dropped {dropped}"
    if cmd == "drain":
        for k in taken:
            c.remove(src, k)
        text += f" cleared {c.compact(src) if taken else 0}"
    return out + [text]


def solve(case):
    lib = oracle("kvtape", case["fixtures"]["kvtape"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        if line.strip():
            out += _job(lib, c, line)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"kvtape": c._dump()}, "calls": {"kvtape": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"kvtape": fixture}}


def public():
    return [
        _case("merge branch main take\nmerge branch main keep\n"),
        _case("merge stage main sum\nmerge stage branch max p\ndrain branch fresh keep\n"),
        _case("merge ghost main take\nmerge main Bad! sum\ndrain stage main sum\n"),
        _case("drain bulk main max item.\nmerge main bulk sum item.1\n"),
        _case("merge main branch sum\nmerge branch main max\ndrain main stage take\n"),
    ]


_WORDS = ["apple", "bolt", "cedar", "dune", "ember", "fjord", "gale", "heron", "iris", "jade", "kelp", "lumen"]
_TAPES = ["main", "branch", "stage", "bulk", "attic", "vault"]
_BIG = 2**53


def _value(rng, big):
    r = rng.random()
    if r < big:
        return rng.choice([1, 1, -1]) * rng.randint(_BIG // 2, _BIG - 1)
    if r < 0.15:
        return 0
    return rng.randint(-500, 500)


def _fixture(rng, names):
    out, big = [], rng.choice([0.04, 0.12, 0.5])
    pool = [f"{w}.{i:02d}" for w in rng.sample(_WORDS, 3) for i in range(rng.randint(8, 50))]
    for name in names:
        out.append(f"tape {name}")
        keys = []
        for _ in range(rng.choice([0, rng.randint(1, 30), rng.randint(60, 240), rng.randint(60, 240)])):
            if keys and rng.random() < 0.15:
                out.append(f"del {rng.choice(keys)}")
            else:
                k = rng.choice(pool)
                keys.append(k)
                out.append(f"put {k} {_value(rng, big)}")
    return "".join(x + "\n" for x in out), pool


def hidden(rng):
    cases = []
    for _ in range(40):
        names = rng.sample(_TAPES, rng.randint(2, 5))
        fixture, pool = _fixture(rng, names)
        extra = ["fresh", "ghost", "Bad!", "x" * 17]
        lines = []
        for _ in range(rng.randint(1, 6)):
            src = rng.choice(names) if rng.random() < 0.9 else rng.choice(extra)
            dst = rng.choice([n for n in names + extra[:1] if n != src] or ["fresh2"])
            if rng.random() < 0.06:
                dst = rng.choice(extra[1:])
            prefix = rng.choice(["", "", rng.choice(pool)[:2], rng.choice(pool).split(".")[0] + ".", rng.choice(pool)[:-1], "zz"])
            cmd = "drain" if rng.random() < 0.3 else "merge"
            lines.append(f"{cmd} {src} {dst} {rng.choice(RULES + ("sum",))} {prefix}".rstrip())
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
