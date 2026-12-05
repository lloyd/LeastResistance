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
sub 1 big
stall 1 3
dead 1 50 8 20
dead 1 60 9 -30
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

TRIES = 3
EVERYTHING = 2**62


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    on = {}
    for sub in c.pu_subscriptions():
        on.setdefault(c.pu_target(sub), []).append(sub)
    out = []
    failed = [0]

    def handler(ev):
        if ev.value >= 0:
            return True
        failed[0] += 1
        return False

    def order(name, seen, acc, kids):
        seen.add(name)
        for child in kids:
            if child not in seen:
                order(child, seen, acc, c.pu_children(child))
        acc.append(name)

    for line in case["stdin"].splitlines():
        name = line.strip()
        if not name:
            continue
        try:
            kids = c.pu_children(name)
        except lib.NotFound:
            out.append(f"{name} missing")
            continue
        except lib.Invalid:
            out.append(f"{name} invalid")
            continue
        out.append(f"teardown {name}")
        doomed = []
        order(name, set(), doomed, kids)
        for stream in doomed:
            for sub in on.get(stream, []):
                skipped = c.pu_skip_backlog(sub)
                c.pu_attach(sub, handler)
                failed[0] = 0
                moved = None
                for _ in range(TRIES):
                    try:
                        moved = c.pu_redrive(sub)
                        break
                    except lib.Retryable:
                        pass
                purged = c.pu_purge(sub) if moved is None or failed[0] else 0
                acked = c.pu_ack(sub, EVERYTHING)
                c.pu_unsubscribe(sub)
                how = "stalled" if moved is None else f"redriven {moved}"
                out.append(f"  sub {sub} skipped {skipped} {how} purged {purged} acked {acked}")
            c.pu_drop_stream(stream)
            out.append(f"  dropped {stream}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("clicks\n"),
        _case("temps\n"),
        _case("orders\nboth\nghost\nBad!\n"),
        _case("dbl\ncalm\ntrio\nclicks\ntemps\n"),
        _case("big\nbig\n"),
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
        fixture, _, names = _fixture(rng, subs=(1, 12), longest=rng.choice([5, 30, 150]), sched=(0, 30))
        picks = []
        for _ in range(rng.randint(1, 5)):
            r = rng.random()
            if r < 0.8:
                picks.append(rng.choice(names))
            elif r < 0.9:
                picks.append(rng.choice(["ghost", "zz", "clicks", "mix"]))
            else:
                picks.append(rng.choice(["Bad!", "a-b", "x" * 17]))
        cases.append(_case("".join(x + "\n" for x in picks), fixture))
    return cases
