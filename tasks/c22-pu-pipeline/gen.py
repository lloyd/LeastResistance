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


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    out, last, mine = [], {}, []

    def watcher(sub_box):
        def cb(ev):
            out.append(f"got {sub_box[0]} {ev.id} {ev.tick} {ev.value}")
            last[sub_box[0]] = ev.id
            return True
        return cb

    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        op, a = f[0], f[1:]
        try:
            if op == "source":
                c.pu_open_source(a[0])
                out.append("ok")
            elif op == "map":
                c.pu_map(a[0], a[1], int(a[2]), int(a[3]))
                out.append("ok")
            elif op == "filter":
                c.pu_filter(a[0], a[1], int(a[2]), int(a[3]))
                out.append("ok")
            elif op == "window":
                c.pu_window(a[0], a[1], int(a[2]))
                out.append("ok")
            elif op == "debounce":
                c.pu_debounce(a[0], a[1], int(a[2]))
                out.append("ok")
            elif op == "merge":
                c.pu_merge(a[0], a[1], a[2])
                out.append("ok")
            elif op == "watch":
                box = [0]
                box[0] = c.pu_subscribe(a[0], watcher(box))
                mine.append(box[0])
                out.append(f"watching {a[0]} as {box[0]}")
            elif op == "publish":
                out.append(f"published {c.pu_publish(a[0], int(a[1]))}")
            elif op == "run":
                out.append(f"emitted {c.pu_advance(int(a[0]))}")
        except lib.Error as e:
            out.append(f"error {e.kind}")
    for sub in mine:
        acked = c.pu_ack(sub, last[sub]) if sub in last else 0
        out.append(f"{sub} acked {acked}")
        c.pu_unsubscribe(sub)
        out.append(f"{sub} closed")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("map tens clicks 10 0\nwatch tens\nwatch big\nrun 6\n"),
        _case("source pings\nwindow pairs pings 2\nmerge mix pings pairs\nwatch mix\npublish pings 4\n"
              "publish pings 7\npublish orders 3\npublish dbl 1\n"),
        _case("map dbl clicks 2 0\nfilter odd clicks 0 1\ndebounce slow nope 3\nwatch Big\n"
              "debounce slow temps 2\nwatch slow\nwatch temps\nrun 10\n"),
        _case("watch both\nwatch trio\nrun 3\npublish clicks 11\npublish clicks -2\nrun 20\nrun 5\n"),
        _case("filter neg dbl 2 1\nmap flip neg -1 0\nwatch flip\nwatch neg\nwatch dbl\n"
              "publish clicks 999999999999\npublish clicks -4\nrun 4\nrun 0\nrun -1\n"),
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


def _command(rng, names, srcs, fresh):
    r = rng.random()
    if r < 0.08:
        name = rng.choice(fresh) if rng.random() < 0.9 else rng.choice(["Bad", "a-b", "x" * 17])
        srcs.append(name)
        names.append(name)
        return f"source {name}"
    if r < 0.35:
        kind = rng.choice(["map", "filter", "window", "debounce", "merge"])
        name = rng.choice(fresh) if rng.random() < 0.85 else rng.choice(names + ["Bad"])
        p = rng.choice(names) if rng.random() < 0.9 else rng.choice(["ghost", "Nope"])
        if kind == "map":
            args = f"{rng.choice([-2, -1, 2, 3, 10, 1000, 1001, 999999])} {rng.randint(-30, 30)}"
        elif kind == "filter":
            m = rng.choice([2, 3, 5, 7, 0, 1001])
            args = f"{m} {rng.randrange(max(m, 1)) if rng.random() < 0.9 else m}"
        elif kind == "window":
            args = str(rng.choice([2, 3, 4, 0, 101]))
        elif kind == "debounce":
            args = str(rng.choice([1, 2, 3, 5, 0, 2000]))
        else:
            args = rng.choice(names) if rng.random() < 0.9 else p
        names.append(name)
        return f"{kind} {name} {p} {args}"
    if r < 0.5:
        return f"watch {rng.choice(names) if rng.random() < 0.9 else rng.choice(['ghost', 'Bad'])}"
    if r < 0.8:
        s = rng.choice(srcs) if rng.random() < 0.85 else rng.choice(names + ["ghost"])
        v = rng.randint(-60, 99) if rng.random() < 0.95 else rng.choice([10**12, -(10**12), 10**12 + 1])
        return f"publish {s} {v}"
    return f"run {rng.choice([0, 1, 2, 3, 5, 8, 13, 30, 70]) if rng.random() < 0.97 else -1}"


def hidden(rng):
    cases = []
    for n in range(45):
        fixture, srcs, names = _fixture(rng, subs=(0, 4), longest=4, sched=(0, 60))
        fresh = [f"s{i}" for i in range(12)] + ["alpha", "beta", "gamma", "delta"]
        srcs, names = list(srcs), list(names)
        lines = [_command(rng, names, srcs, fresh) for _ in range(rng.randint(4, 30 if n < 35 else 120))]
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
