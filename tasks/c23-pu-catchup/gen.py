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


class _Tally:
    def __init__(self, floor):
        self.floor = floor
        self.handled = self.rejected = self.total = 0
        self.top = None

    def __call__(self, ev):
        if ev.value < self.floor:
            self.rejected += 1
            return False
        self.handled += 1
        self.total += ev.value
        self.top = ev.id
        return True


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    out, attached = [], []
    for line in lines[:-1]:
        sub, floor = (int(x) for x in line.split())
        tally = _Tally(floor)
        try:
            n = c.pu_attach(sub, tally)
        except lib.NotFound:
            out.append(f"{sub} missing")
            continue
        except lib.Conflict:
            out.append(f"{sub} busy")
            continue
        attached.append((sub, tally))
        out.append(f"{sub} attached {n}")
    until = int(lines[-1].split()[1])
    try:
        out.append(f"clock {until} emitted {c.pu_advance_to(until)}")
    except lib.Invalid:
        out.append(f"cannot advance to {until}")
    for sub, t in attached:
        acked = c.pu_ack(sub, t.top) if t.top is not None else 0
        out.append(f"{sub} handled {t.handled} rejected {t.rejected} sum {t.total} acked {acked}")
        c.pu_detach(sub)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("3 10\n6 0\nuntil 30\n"),
        _case("2 0\n4 25\n5 1\n2 3\nuntil 26\n"),
        _case("3 -100\nuntil 10\n"),
        _case("6 20\n4 -1000\n3 22\n2 6\nuntil 40\n"),
        _case("4 100\nuntil 20\n"),
    ]


_SOURCES = ["clicks", "temps", "orders", "pings", "trades", "sensor"]
_DERIVED = ["dbl", "evens", "trio", "calm", "both", "big", "odd", "neg", "tens", "pairs", "slow", "mix"]


def _fixture(rng, subs=(0, 8), longest=6, sched=(0, 40)):
    """A random store in the library's own dump format: a DAG of streams,
    future scheduled values, and subscriptions holding past events."""
    clock = rng.randint(0, 60)
    srcs = rng.sample(_SOURCES, rng.randint(1, 4))
    names, lines = list(srcs), {s: f"stream {s} source {rng.randint(0, 80)}" for s in srcs}
    for name in rng.sample(_DERIVED, rng.randint(0, 7)):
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
        fixture, _, _ = _fixture(rng, subs=(1, 10), longest=rng.choice([5, 30, 120]), sched=(5, 80))
        ids = [int(ln.split()[1]) for ln in fixture.splitlines() if ln.startswith("sub ")]
        clock = int(fixture.split()[1])
        picks = rng.sample(ids, rng.randint(1, len(ids)))
        lines = []
        for sub in picks:
            lines.append(f"{sub} {rng.randint(-60, 100)}")
            if rng.random() < 0.1:
                lines.append(f"{rng.randint(1, 40)} {rng.randint(-60, 100)}")
            if rng.random() < 0.08:
                lines.append(f"{sub} {rng.randint(-60, 100)}")
        lines.append(f"until {clock + (rng.randint(0, 70) if rng.random() < 0.9 else -rng.randint(1, 5))}")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
