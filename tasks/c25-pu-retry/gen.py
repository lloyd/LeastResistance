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

TRIES = 3
EVERYTHING = 2**62


def solve(case):
    lib = oracle("pulse", case["fixtures"]["pulse"])
    c = lib.connect()
    out = []

    def handler_for(sub_box):
        def handler(ev):
            ok = ev.value >= 0
            out.append(f"got {sub_box[0]} {ev.id} {ev.value} {'ok' if ok else 'fail'}")
            return ok
        return handler

    def retried(fn):
        for k in range(1, TRIES + 1):
            try:
                return fn(), k
            except lib.Retryable:
                if k == TRIES:
                    raise

    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        op, a = f[0], f[1:]
        try:
            if op == "watch":
                box = [0]
                box[0] = c.pu_subscribe(a[0], handler_for(box))
                out.append(f"watching {a[0]} as {box[0]}")
            elif op == "attach":
                sub = int(a[0])
                out.append(f"attached {sub} handled {c.pu_attach(sub, handler_for([sub]))}")
            elif op == "detach":
                c.pu_detach(int(a[0]))
                out.append(f"detached {a[0]}")
            elif op == "status":
                sub = int(a[0])
                target = c.pu_target(sub)
                out.append(f"{sub} on {target} {'attached' if c.pu_attached(sub) else 'detached'}")
            elif op == "publish":
                eid, k = retried(lambda: c.pu_publish(a[0], int(a[1])))
                out.append(f"published {eid} tries {k}")
            elif op == "at":
                c.pu_schedule(a[0], int(a[1]), int(a[2]))
                out.append("scheduled")
            elif op == "cancel":
                out.append(f"cancelled {c.pu_cancel_scheduled(a[0], int(a[1]))}")
            elif op == "run":
                out.append(f"emitted {c.pu_advance(int(a[0]))}")
            elif op == "next":
                try:
                    out.append(f"next {c.pu_next_due()}")
                except lib.NotFound:
                    out.append("next none")
            elif op == "now":
                out.append(f"now {c.pu_now()}")
            elif op == "redrive":
                sub = int(a[0])
                moved, k = retried(lambda: c.pu_redrive(sub))
                out.append(f"redriven {sub} moved {moved} tries {k}")
            elif op == "nack":
                c.pu_nack(int(a[0]), int(a[1]))
                out.append("nacked")
            elif op == "ack":
                out.append(f"acked {c.pu_ack(int(a[0]), EVERYTHING)}")
        except lib.Retryable:
            out.append(f"gave up after {TRIES} tries")
        except lib.Error as e:
            out.append(f"error {e.kind}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"pulse": c._dump()}, "calls": {"pulse": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"pulse": fixture}}


def public():
    return [
        _case("attach 4\nredrive 4\nstatus 4\nack 4\nstatus 5\nredrive 2\n"),
        _case("watch orders\npublish orders 7\npublish orders -8\nat orders 21 3\nnext\nrun 3\nnow\nack 7\n"),
        _case("attach 2\nnack 2 104\nnack 2 104\nredrive 2\ndetach 2\ndetach 2\nredrive 2\nack 2\n"),
        _case("watch calm\ncancel temps 22\ncancel temps 99\ncancel calm 1\nat temps 20 5\nat temps 1000000000001 5\n"
              "next\nrun 30\nnext\nattach 6\n"),
        _case("attach 3\nattach 3\npublish clicks -1\npublish clicks 2\nstatus 3\nnack 3 125\nredrive 3\n"
              "redrive 9\nack 3\nack 3\n"),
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
    for n in range(45):
        fixture, srcs, names = _fixture(rng, subs=(1, 6), longest=6, sched=(0, 40))
        subs = [int(ln.split()[1]) for ln in fixture.splitlines() if ln.startswith("sub ")]
        pending = [(int(ln.split()[1]), int(ln.split()[2])) for ln in fixture.splitlines() if ln.startswith("pending ")]
        nxt = int(fixture.split("next_sub ")[1].split()[0])
        clock = int(fixture.split()[1])
        lines = []
        for _ in range(rng.randint(5, 30 if n < 38 else 150)):
            r = rng.random()
            sub = rng.choice(subs + [nxt, nxt + 1, 999]) if rng.random() < 0.9 else rng.randint(1, 30)
            src = rng.choice(srcs) if rng.random() < 0.85 else rng.choice(names + ["ghost", "Bad"])
            if r < 0.08:
                lines.append(f"watch {rng.choice(names) if rng.random() < 0.9 else 'ghost'}")
            elif r < 0.2:
                lines.append(f"attach {sub}")
            elif r < 0.25:
                lines.append(f"detach {sub}")
            elif r < 0.3:
                lines.append(f"status {sub}")
            elif r < 0.48:
                lines.append(f"publish {src} {rng.randint(-40, 99)}")
            elif r < 0.55:
                lines.append(f"at {src} {clock + rng.randint(-2, 60)} {rng.randint(-40, 99)}")
            elif r < 0.6:
                lines.append(f"cancel {src} {clock + rng.randint(1, 60)}")
            elif r < 0.68:
                lines.append(f"run {rng.choice([0, 1, 3, 7, 15, 40])}")
            elif r < 0.71:
                lines.append("next")
            elif r < 0.73:
                lines.append("now")
            elif r < 0.85:
                lines.append(f"redrive {sub}")
            elif r < 0.92:
                if pending and rng.random() < 0.8:
                    lines.append("nack %d %d" % rng.choice(pending))
                else:
                    lines.append(f"nack {sub} {rng.randint(1, 500)}")
            else:
                lines.append(f"ack {sub}")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
