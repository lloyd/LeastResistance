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


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    lines = [ln.split() for ln in case["stdin"].splitlines() if ln.strip()]
    stream = lines[0][1]
    flaky = {int(f[1]): int(f[2]) for f in lines if f[0] == "flaky"}
    ticks = next(int(f[1]) for f in lines if f[0] == "run")
    rounds = next(int(f[1]) for f in lines if f[0] == "rounds")
    out = []
    tries, seen = {}, {"handled": 0, "failed": 0, "top": None}

    def handler(ev):
        tries[ev.id] = tries.get(ev.id, 0) + 1
        if tries[ev.id] <= flaky.get(ev.value, 0):
            seen["failed"] += 1
            return False
        seen["handled"] += 1
        if seen["top"] is None or ev.id > seen["top"]:
            seen["top"] = ev.id
        return True

    try:
        sub = c.pu_subscribe(stream, handler)
    except lib.Error as e:
        out.append(f"error {e.kind}")
        return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}
    out.append(f"watching {stream} as {sub}")
    emitted = c.pu_advance(ticks)
    out.append(f"run emitted {emitted} handled {seen['handled']} failed {seen['failed']}")
    left = seen["failed"]
    for k in range(1, rounds + 1):
        if left == 0:
            break
        moved = c.pu_redrive(sub)
        left -= moved
        out.append(f"round {k} moved {moved} left {left}")
    if left > 0:
        after = 0
        while True:
            page = c.pu_dead_letters(sub, after, PAGE)
            out += [f"dead {e.id} {e.tick} {e.value}" for e in page]
            if len(page) < PAGE:
                break
            after = page[-1].id
        out.append(f"purged {c.pu_purge(sub)}")
    acked = c.pu_ack(sub, seen["top"]) if seen["top"] is not None else 0
    out.append(f"acked {acked}")
    c.pu_unsubscribe(sub)
    out.append(f"closed {sub}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("watch clicks\nflaky 10 1\nflaky -3 5\nrun 12\nrounds 3\n"),
        _case("watch nope\nflaky 1 1\nrun 5\nrounds 2\n"),
        _case("watch both\nflaky 40 2\nflaky 15 1\nrun 15\nrounds 1\n"),
        _case("watch temps\nrun 20\nrounds 5\n"),
        _case("watch dbl\nflaky 11 1\nflaky 21 2\nflaky -5 9\nflaky 41 3\nrun 40\nrounds 4\n"),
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


def _seen(fixture, stream, ticks):
    """The values a subscription on the stream would see during the run."""
    c = oracle("pulse", fixture).connect()
    values = []
    c.pu_subscribe(stream, lambda ev: values.append(ev.value) or True)
    c.pu_advance(ticks)
    return values


def hidden(rng):
    cases = []
    for n in range(40):
        fixture, _, names = _fixture(rng, subs=(0, 5), longest=4, sched=(10, 70) if n < 34 else (150, 400))
        stream = rng.choice(names) if rng.random() < 0.93 else rng.choice(["ghost", "Bad"])
        ticks = rng.randint(5, 70)
        values = _seen(fixture, stream, ticks) if stream in names else []
        lines = [f"watch {stream}"]
        for v in rng.sample(sorted(set(values)), min(len(set(values)), rng.randint(0, 8))):
            lines.append(f"flaky {v} {rng.choice([1, 1, 2, 3, 4, 9])}")
        if rng.random() < 0.3:
            lines.append(f"flaky {rng.randint(-50, 99)} {rng.randint(1, 3)}")
        lines.append(f"run {ticks}")
        lines.append(f"rounds {rng.randint(0, 5)}")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
