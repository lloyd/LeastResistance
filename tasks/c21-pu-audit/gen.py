from lr.libs import oracle

FIXTURE = """clock 20
next_event 140
next_sub 7
stream big filter 9 clicks 10 0
stream both merge 12 clicks orders
stream calm debounce 3 temps 5 0 0
stream clicks source 41
stream dbl map 30 clicks 2 1
stream orders source 9
stream temps source 25
stream trio window 13 clicks 3 1 7
jam orders 2
at 22 clicks 5
at 22 temps 18
at 23 orders 40
at 25 clicks 10
at 25 clicks -3
at 27 temps 21
at 28 temps 22
at 30 clicks 20
at 31 orders 15
at 34 temps 19
sub 2 clicks
pending 2 101 15 4
pending 2 104 16 10
dead 2 99 14 -5
sub 3 dbl
backlog 3 120 18 9
backlog 3 125 19 21
sub 4 temps
stall 4 2
pending 4 111 17 29
dead 4 110 17 30
dead 4 112 17 31
sub 6 calm
backlog 6 130 19 18
"""

PAGE = 100


def _count_events(read, sub):
    after, n = 0, 0
    while True:
        page = read(sub, after, PAGE)
        n += len(page)
        if len(page) < PAGE:
            return n
        after = page[-1].id


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    on = {}
    for sub in c.pu_subscriptions():
        on.setdefault(c.pu_target(sub), []).append(sub)
    names, seen, out = None, {}, []

    def report(name):
        if name in seen:
            return seen[name]
        try:
            kind = c.pu_kind(name)
        except lib.NotFound:
            lines = [f"{name} missing"]
        except lib.Invalid:
            lines = [f"{name} invalid"]
        else:
            head = f"{name} {kind}"
            if kind != "source":
                head += " from " + " ".join(c.pu_parents(name))
            lines = [f"{head} emitted {c.pu_emitted(name)}"]
            if kind == "source":
                start = 0
                while True:
                    page = c.pu_scheduled(name, start, PAGE)
                    start += len(page)
                    if len(page) < PAGE:
                        break
                lines.append(f"  scheduled {start}")
            for sub in on.get(name, []):
                p = _count_events(c.pu_pending, sub)
                d = _count_events(c.pu_dead_letters, sub)
                b = _count_events(c.pu_backlog, sub)
                lines.append(f"  sub {sub} pending {p} dead {d} backlog {b}")
        seen[name] = lines
        return lines

    for line in case["stdin"].splitlines():
        q = line.strip()
        if q == "*":
            if names is None:
                names = c.pu_streams()
            for name in names:
                out += report(name)
        elif q:
            out += report(q)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("clicks\ntemps\n"),
        _case("*\n"),
        _case("dbl\nghost\nCalm\nboth\n"),
        _case("trio\nbig\norders\ntrio\n"),
        _case("calm\n*\nclicks\n"),
    ]


_SOURCES = ["clicks", "temps", "orders", "pings", "trades", "sensor"]
_DERIVED = ["dbl", "evens", "trio", "calm", "both", "big", "odd", "neg", "tens", "pairs", "slow", "mix"]


def _fixture(rng, subs=(0, 8), longest=6, sched=(0, 40), sources=(1, 4), derived=(0, 7)):
    """A random store in the library's own dump format: a DAG of streams,
    future scheduled values, and subscriptions holding past events."""
    clock = rng.randint(0, 60)
    srcs = rng.sample(_SOURCES, rng.randint(*sources))
    names, lines = list(srcs), {s: f"stream {s} source {rng.randint(0, 80)}" for s in srcs}
    for name in rng.sample(_DERIVED, rng.randint(*derived)):
        kind = rng.choice(["map", "filter", "window", "debounce", "merge"])
        if kind == "merge" and len(names) < 2:
            kind = "map"
        p = rng.choice(names)
        if kind == "map":
            rest = f"{p} {rng.choice([-3, -1, 2, 3, 10])} {rng.randint(-20, 20)}"
        elif kind == "filter":
            m = rng.randint(2, 7)
            rest = f"{p} {m} {rng.randrange(m)}"
        elif kind == "window":
            size = rng.randint(2, 5)
            fill = rng.randrange(size)
            rest = f"{p} {size} {fill} {sum(rng.randint(-50, 99) for _ in range(fill))}"
        elif kind == "debounce":
            quiet = rng.randint(1, 6)
            if rng.random() < 0.5:
                rest = f"{p} {quiet} {clock + rng.randint(1, quiet)} {rng.randint(-50, 99)}"
            else:
                rest = f"{p} {quiet} 0 0"
        else:
            rest = " ".join(rng.sample(names, 2))
        lines[name] = f"stream {name} {kind} {rng.randint(0, 50)} {rest}"
        names.append(name)
    events = rng.randint(200, 400) + 3 * longest
    out = [f"clock {clock}", f"next_event {events}"]
    body = [lines[n] for n in sorted(lines)]
    body += [f"jam {s} {rng.randint(1, 3)}" for s in sorted(srcs) if rng.random() < 0.3]
    at = [(clock + rng.randint(1, 60), rng.choice(srcs), rng.randint(-50, 99)) for _ in range(rng.randint(*sched))]
    at.sort(key=lambda e: (e[0], e[1]))
    body += [f"at {t} {s} {v}" for t, s, v in at]
    sid = rng.randint(0, 20)
    for _ in range(rng.randint(*subs)):
        sid += rng.randint(1, 3)
        body.append(f"sub {sid} {rng.choice(names)}")
        if rng.random() < 0.3:
            body.append(f"stall {sid} {rng.randint(1, 4)}")
        size = [rng.randint(0, longest) if rng.random() < 0.7 else 0 for _ in range(3)]
        ids = sorted(rng.sample(range(1, events), sum(size)))
        rng.shuffle(ids)
        for k, n in zip(("pending", "dead", "backlog"), size):
            mine, ids = sorted(ids[:n]), ids[n:]
            body += [f"{k} {sid} {i} {i * clock // events} {rng.randint(-50, 99)}" for i in mine]
    out.append(f"next_sub {sid + rng.randint(1, 3)}")
    return "".join(x + "\n" for x in out + body), srcs, names


def hidden(rng):
    cases = []
    for n in range(40):
        fixture, _, names = _fixture(rng, subs=(8, 30), longest=rng.choice([6, 6, 6, 40, 120, 260]),
                                     sched=(0, 230), sources=(2, 5), derived=(4, 12))
        # Repeated names and several `*` make a run that rereads pay for it.
        favourites = rng.sample(names, min(len(names), rng.randint(1, 3)))
        queries = []
        for _ in range(rng.randint(8, 24)):
            r = rng.random()
            if r < 0.35:
                queries.append(rng.choice(favourites))
            elif r < 0.6:
                queries.append(rng.choice(names))
            elif r < 0.8:
                queries.append("*")
            elif r < 0.92:
                queries.append(rng.choice(["ghost", "zz9", "clicks", "dbl", "mix", "x_1"]))
            else:
                queries.append(rng.choice(["Bad", "a-b", "x" * 17, "tab\\t"]))
        cases.append(_case("".join(q + "\n" for q in queries), fixture))
    return cases
