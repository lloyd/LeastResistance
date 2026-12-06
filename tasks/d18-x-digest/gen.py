import random

from lr.libs import oracle

PAGE = 100
TRIES = 3
WIDTH = 12
NEXT = "next"

SOURCES = ["clicks", "temps", "orders", "pings", "trades", "sensor", "audit", "door", "meter"]
DERIVED = ["dbl", "evens", "trio", "calm", "both", "big", "odd", "neg", "tens", "pairs", "slow", "mix"]
LABELS = ["Clicks", "Front door", "Orders (eu)", "Temps", "Pings", "Trades", "Big sums", "Quiet spells",
          "Audit trail", "Meter 7", "Odd ones", "Mixed bag"]
PREFIXES = ["rep", "digest_", "w", "daily", "r_"]
INDEXES = ["index", "toc", "chapters", "all_reports"]


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def window_prefix(end):
    return f"w:{end:0{WIDTH}d}:"


class _Crash(Exception):
    """Stops an earlier run part way, as a crash would."""


class _Counted:
    """Forwards calls to a client or builder, crashing the run before the
    call that would exceed its budget."""

    def __init__(self, run, target, builder):
        self._run, self._target, self._builder = run, target, builder

    def __getattr__(self, name):
        fn = getattr(self._target, name)

        def call(*args):
            self._run.spend()
            got = fn(*args)
            return _Counted(self._run, got, self._builder) if isinstance(got, self._builder) else got
        return call


class Watch:
    def __init__(self, sub, label, floor):
        self.sub, self.label, self.floor = sub, label, floor
        self.rejected = 0

    def handle(self, event):
        if event.value >= self.floor:
            return True
        self.rejected += 1
        return False


class Run:
    """The workflow, driving one oracle client per library."""

    def __init__(self, fixtures, stdin, crash=None):
        self.pu, self.dw, self.kv = (oracle(x, fixtures[x]) for x in ("pulse", "docweave", "kvtape"))
        self.raw = (self.pu.connect(), self.dw.connect(), self.kv.connect())
        self.budget, self.spent, self.marks = crash, 0, []
        if crash is None:
            self.p, self.d, self.k = self.raw
        else:
            self.p, self.d, self.k = (_Counted(self, c, self.dw.Builder) for c in self.raw)
        self.watches_in = []
        for line in stdin.splitlines():
            f = line.split()
            if not f:
                continue
            if f[0] == "tape":
                self.tape = f[1]
            elif f[0] == "reports":
                self.prefix = f[1]
            elif f[0] == "index":
                self.index_name = f[1]
            elif f[0] == "window":
                self.size, self.first, self.until = int(f[1]), int(f[2]), int(f[3])
            elif f[0] == "notify":
                self.source = f[1]
            elif f[0] == "follow":
                self.watches_in.append((int(f[1]), line.split(" ", 3)[3], int(f[2])))
        self.lines = []

    def spend(self):
        if self.spent == self.budget:
            raise _Crash()
        self.spent += 1

    def out(self, s):
        self.lines.append(s)

    def attach(self):
        p, pu = self.p, self.pu
        watches = []
        for sub, label, floor in self.watches_in:
            w = Watch(sub, label, floor)
            try:
                handled = p.pu_attach(sub, w.handle)
            except pu.Error as e:
                self.out(f"{sub}: {e.kind}")
                continue
            text = f"{sub}: attached {handled}"
            if p.pu_dead_letters(sub, 0, 1):
                for n in range(TRIES):
                    try:
                        text += f" redrove {p.pu_redrive(sub)}"
                        break
                    except pu.Retryable:
                        if n == TRIES - 1:
                            text += " stalled"
            self.out(text)
            watches.append(w)
        return watches

    def due(self, sub, end):
        evs, after = [], 0
        while True:
            page = self.p.pu_pending(sub, after, PAGE)
            evs += [e for e in page if e.tick <= end]
            if len(page) < PAGE or page[-1].tick > end:
                return evs
            after = page[-1].id

    def weave(self, start, body):
        """Builds and commits a document; raises the failure that ends it."""
        dw = self.dw
        for build in range(TRIES):
            b = start()
            try:
                body(b)
            except dw.Broken:
                b.dw_abandon()
                if build == TRIES - 1:
                    raise
                continue
            except dw.Error:
                b.dw_abandon()
                raise
            for n in range(TRIES):
                try:
                    return b.dw_commit()
                except dw.Busy:
                    if n == TRIES - 1:
                        b.dw_abandon()
                        raise

    def render(self, name, start, end, report):
        def body(b):
            b.dw_attr("from", str(start))
            b.dw_attr("to", str(end))
            for w, evs in report:
                if not evs:
                    continue
                b.dw_open_section(w.label)
                b.dw_attr("sub", str(w.sub))
                b.dw_open_list(False)
                for e in evs:
                    b.dw_item(f"#{e.id} at {e.tick}: {e.value}")
                b.dw_close_list()
                b.dw_para(f"total {sum(e.value for e in evs)}")
                b.dw_close_section()
        return self.weave(lambda: self.d.dw_begin(name), body)

    def archive(self, end, report):
        k, tape, pre = self.k, self.tape, window_prefix(end)
        live = dict(k.scan(tape, pre, "", PAGE))
        want = [(pre + "count", sum(len(evs) for _, evs in report))]
        want += [(f"{pre}sub:{w.sub}", sum(e.value for e in evs)) for w, evs in report if evs]
        for key, value in want:
            if live.get(key) != value:
                k.put(tape, key, value)
        k.put(tape, NEXT, end)

    def index(self):
        d, dw, k, name = self.d, self.dw, self.k, self.index_name
        try:
            exists = d.dw_exists(name)
        except dw.Error as e:
            self.out(f"index: {e.kind}")
            return
        root, upto = None, 0
        if exists:
            root = d.dw_root(name)
            kids = d.dw_children(name, root)
            if kids:
                try:
                    upto = int(d.dw_get_attr(name, kids[-1], "to"))
                except dw.NotFound:
                    pass
        new, after = [], ""
        while True:
            page = k.scan(self.tape, "w:", after, PAGE)
            for key, value in page:
                if key.endswith(":count") and int(key[2:2 + WIDTH]) > upto:
                    new.append((int(key[2:2 + WIDTH]), value))
            if len(page) < PAGE:
                break
            after = page[-1][0]
        if not new:
            self.out(f"index {name} added 0")
            return

        def body(b):
            for end, n in new:
                b.dw_open_para()
                b.dw_attr("to", str(end))
                b.dw_plain(f"{end}: {n} events")
                b.dw_close_para()
        try:
            self.weave(lambda: d.dw_graft(name, root, -1) if exists else d.dw_begin(name), body)
        except dw.Error as e:
            self.out(f"index: {e.kind}")
            return
        self.out(f"index {name} added {len(new)}")

    def go(self):
        p, d, k, pu, dw, kv = self.p, self.d, self.k, self.pu, self.dw, self.kv
        try:
            try:
                k.open(self.tape)
            except kv.NotFound:
                k.create(self.tape)
        except kv.Error as e:
            self.out(f"tape: {e.kind}")
            return
        try:
            nxt = k.get(self.tape, NEXT)
        except kv.NotFound:
            nxt = self.first
        self.out(f"start {nxt}")
        clock = p.pu_now()
        watches = self.attach()
        windows = events = 0
        while nxt + self.size <= self.until:
            start, end = nxt, nxt + self.size
            if clock < end:
                p.pu_advance_to(end)
                clock = end
            due = {w.sub: self.due(w.sub, end) for w in watches}
            report = [(w, [e for e in due[w.sub] if e.tick > start]) for w in watches]
            name = f"{self.prefix}{end}"
            try:
                made = None if d.dw_exists(name) else self.render(name, start, end, report)
            except dw.Error as e:
                self.out(f"{end}: {e.kind}")
                break
            self.marks.append(self.spent)
            self.archive(end, report)
            acked = sum(p.pu_ack(w.sub, due[w.sub][-1].id) for w in watches if due[w.sub])
            count = sum(len(evs) for _, evs in report)
            how = "kept" if made is None else f"made {made}"
            self.out(f"{end}: {name} {how} events {count} acked {acked}")
            windows += 1
            events += count
            nxt = end
        self.index()
        if events:
            for n in range(TRIES):
                try:
                    self.out(f"notified {p.pu_publish(self.source, events)}")
                    break
                except pu.Retryable:
                    if n == TRIES - 1:
                        self.out("notify retryable")
                except pu.Error as e:
                    self.out(f"notify {e.kind}")
                    break
        rejected = sum(w.rejected for w in watches)
        self.out(f"reported {windows} windows {events} events rejected {rejected}")

    def result(self):
        p, d, k = self.raw
        return {"stdout": _lines(self.lines), "state": {"pulse": p._dump(), "docweave": d._dump(), "kvtape": k._dump()},
                "calls": {"pulse": p._calls, "docweave": d._calls, "kvtape": k._calls}}


def solve(case):
    r = Run(case["fixtures"], case["stdin"])
    r.go()
    return r.result()


class Events:
    """A pulse store in its dump format: history up to the clock, values
    scheduled after it, and detached subscriptions holding older events."""

    def __init__(self, rng, clock, next_event, horizon):
        self.rng, self.clock, self.next_event, self.horizon = rng, clock, next_event, horizon
        self.streams, self.names, self.sources = {}, [], []
        self.at, self.subs, self.used = [], [], set()

    def source(self, name, rate):
        rng = self.rng
        self.streams[name] = f"stream {name} source {rng.randint(0, 60)}"
        self.names.append(name)
        self.sources.append(name)
        for t in range(self.clock + 1, self.horizon + 1):
            if rng.random() < rate:
                for _ in range(rng.choice([1, 1, 1, 2])):
                    self.at.append(f"at {t} {name} {rng.randint(-30, 99)}")

    def derived(self, name, kind, parents):
        rng = self.rng
        if kind == "map":
            rest = f"{parents[0]} {rng.choice([-2, 2, 3])} {rng.randint(-20, 20)}"
        elif kind == "filter":
            m = rng.randint(2, 4)
            rest = f"{parents[0]} {m} {rng.randrange(m)}"
        elif kind == "window":
            size = rng.randint(2, 4)
            fill = rng.randrange(size)
            rest = f"{parents[0]} {size} {fill} {sum(rng.randint(-30, 99) for _ in range(fill))}"
        elif kind == "debounce":
            rest = f"{parents[0]} {rng.randint(1, 5)} 0 0"
        else:
            rest = f"{parents[0]} {parents[1]}"
        self.streams[name] = f"stream {name} {kind} {rng.randint(0, 40)} {rest}"
        self.names.append(name)

    def sub(self, sid, stream, pending=0, dead=0, backlog=0):
        rng = self.rng
        free = [i for i in range(1, self.next_event) if i not in self.used]
        ids = sorted(rng.sample(free, pending + dead + backlog))
        self.used.update(ids)
        evs = [(i, i * self.clock // self.next_event, rng.randint(-30, 99)) for i in ids]
        rng.shuffle(evs)
        lists = {"pending": evs[:pending], "dead": evs[pending:pending + dead], "backlog": evs[pending + dead:]}
        self.subs.append((sid, stream, lists))

    def text(self):
        out = [f"clock {self.clock}", f"next_event {self.next_event}",
               f"next_sub {max([s[0] for s in self.subs] + [0]) + 1}"]
        out += [self.streams[n] for n in sorted(self.streams)]
        out += self.at
        for sid, stream, lists in sorted(self.subs):
            out.append(f"sub {sid} {stream}")
            for k in ("pending", "dead", "backlog"):
                out += [f"{k} {sid} {i} {t} {v}" for i, t, v in sorted(lists[k])]
        return _lines(out)


def _other_docs(rng, names):
    out = []
    for name in names:
        out.append(f"doc {name} 4")
        out.append("node 1 0 root")
        out.append(f"node 2 1 para")
        out.append(f"node 3 2 span plain {rng.choice(['first try', 'old notes', 'keep me'])}")
    return out


def _stdin(tape, prefix, index, size, first, until, source, watches):
    rows = [f"tape {tape}", f"reports {prefix}", f"index {index}", f"window {size} {first} {until}",
            f"notify {source}"]
    rows += [f"follow {s} {floor} {label}" for s, label, floor in watches]
    return _lines(rows)


def _earlier(fixtures, stdin, crash):
    """The stores after an earlier run that stopped after `crash` calls on
    all libraries together (or finished, with crash None)."""
    r = Run(fixtures, stdin, crash)
    try:
        r.go()
    except _Crash:
        pass
    p, d, k = r.raw
    return {"pulse": p._dump(), "docweave": d._dump(), "kvtape": k._dump()}


def _crash_point(rng, fixtures, stdin):
    """A call count part way through a run: often just after a report was
    saved, where a crash leaves a report its tape does not record."""
    r = Run(fixtures, stdin, 10**9)
    r.go()
    if r.marks and rng.random() < 0.5:
        return rng.choice(r.marks) + rng.randint(0, 2)
    return rng.randint(1, max(1, r.spent - 1))


def _with_faults(fixtures, jams=(), stalls=(), snags=(), busy=()):
    fx = dict(fixtures)
    fx["pulse"] += _lines([f"jam {s} {n}" for s, n in jams] + [f"stall {s} {n}" for s, n in stalls])
    fx["docweave"] += _lines([f"snag {n}" for n in snags] + [f"stall {n}" for n in busy])
    return fx


def _default():
    rng = random.Random("d18-x-digest")
    ev = Events(rng, clock=96, next_event=120, horizon=260)
    ev.source("clicks", 0.25)
    ev.source("door", 0.15)
    ev.source("audit", 0.0)
    ev.derived("dbl", "map", ["clicks"])
    ev.derived("calm", "debounce", ["door"])
    ev.derived("both", "merge", ["clicks", "door"])
    ev.sub(2, "clicks", pending=2, dead=2, backlog=1)
    ev.sub(3, "door", dead=1, backlog=2)
    ev.sub(4, "both", pending=1)
    ev.sub(5, "calm")
    ev.sub(6, "dbl", backlog=2)
    docs = _other_docs(rng, ["notes", "rep60"])
    base = {"pulse": ev.text(), "docweave": _lines(docs), "kvtape": _lines(["tape misc", "put k1 7"])}
    inputs = [
        _stdin("digest", "rep", "toc", 20, 100, 200, "audit",
               [(2, "Clicks", 0), (3, "Front door", 10), (4, "Both", -100)]),
        _stdin("digest", "rep", "toc", 20, 100, 240, "audit",
               [(2, "Clicks", 0), (3, "Front door", 10), (4, "Both", -100), (6, "Doubled", 50)]),
        _stdin("fresh", "w", "chapters", 30, 90, 200, "audit", [(5, "Quiet spells", 0), (6, "Doubled", 0)]),
        _stdin("digest", "rep", "toc", 20, 100, 200, "clicks",
               [(2, "Clicks", 0), (9, "Nobody", 0), (2, "Again", 0), (3, "Front door", 10)]),
        _stdin("Bad", "rep", "toc", 20, 100, 200, "audit", [(2, "Clicks", 0)]),
    ]
    mid = inputs[0].replace("window 20 100 200", "window 20 100 140")
    fx = _earlier(base, mid, None)
    fx = _earlier(fx, inputs[0], 53)
    return _with_faults(fx, jams=[("audit", 1)], stalls=[(3, 3)], snags=[5, 6], busy=[1]), inputs


FIXTURES, INPUTS = _default()


def public():
    return [{"stdin": s, "fixtures": dict(FIXTURES)} for s in INPUTS]


def _world(rng, big):
    clock = rng.randint(20, 200)
    first = clock + rng.randint(-15, 10)
    size = rng.choice([5, 10, 20, 25] if not big else [10, 12, 15])
    windows = rng.randint(2, 7) if not big else rng.randint(16, 22)
    until = first + size * windows + rng.randint(0, size - 1)
    ev = Events(rng, clock=clock, next_event=rng.randint(clock + 10, clock + 200), horizon=until + 30)
    rate = 0.2 if not big else 0.1
    for s in rng.sample(SOURCES, rng.randint(2, 4)):
        ev.source(s, rng.choice([rate / 2, rate, rate * 1.5]))
    for name in rng.sample(DERIVED, rng.randint(1, 4)):
        kind = rng.choice(["map", "filter", "window", "debounce", "merge"])
        if kind == "merge":
            parents = rng.sample(ev.names, 2)
        else:
            parents = [rng.choice(ev.names)]
        ev.derived(name, kind, parents)
    sids = sorted(rng.sample(range(1, 30), rng.randint(3, 6)))
    for sid in sids:
        small = rng.random() < 0.6
        ev.sub(sid, rng.choice(ev.names), pending=rng.randint(0, 3) if small else 0,
               dead=rng.randint(0, 3) if rng.random() < 0.5 else 0, backlog=rng.randint(0, 3) if small else 0)
    return ev, sids, first, size, until


def hidden(rng):
    cases = []
    for n in range(40):
        big = n >= 34
        ev, sids, first, size, until = _world(rng, big)
        watched = rng.sample(sids, min(len(sids), rng.randint(2, 4 if big else 5)))
        watches = [(s, rng.choice(LABELS), rng.choice([-100, -100, 0, 0, 10, 40])) for s in watched]
        r = rng.random()
        if r < 0.05:
            watches.append((99, "Nobody", 0))
        elif r < 0.1:
            watches.append((watched[0], "Twice", 0))
        elif r < 0.13:
            watches[0] = (watches[0][0], "A heading far too long for any section title, as titles stop at 64", 0)
        tape = rng.choice(["digest", "log", "reports_tape"])
        prefix = rng.choice(PREFIXES)
        index = rng.choice(INDEXES)
        source = rng.choice(ev.sources)
        r = rng.random()
        if r < 0.04:
            tape = "Bad"
        elif r < 0.08:
            prefix = "far_too_long_prefix"
        elif r < 0.11:
            index = "No"
        elif r < 0.15:
            source = rng.choice([x for x in ev.names if x not in ev.sources] or ["nope"])
        stdin = _stdin(tape, prefix, index, size, first, until, source, watches)
        docs = _other_docs(rng, rng.sample(["notes", "old", f"{prefix}1"[:16], "sketch"], rng.randint(1, 3)))
        kv = [f"tape {rng.choice(['misc', 'old'])}", "put k1 3"]
        if rng.random() < 0.2:
            kv += [f"tape {tape}", "put note 1"]
        fx = {"pulse": ev.text(), "docweave": _lines(docs), "kvtape": _lines(kv)}
        if rng.random() < 0.6:
            stop = first + size * rng.randint(0, (until - first) // size // 2)
            fx = _earlier(fx, stdin.replace(f" {first} {until}\n", f" {first} {stop}\n"), None)
        if rng.random() < 0.7:
            fx = _earlier(fx, stdin, _crash_point(rng, fx, stdin))
        jams = [(source, rng.randint(1, 3))] if rng.random() < 0.3 else []
        stalls = [(s, rng.randint(1, 3)) for s in watched if rng.random() < 0.25]
        nodes = 400 if big else 120
        snags = sorted(rng.sample(range(1, nodes), rng.choice([0, 0, 1, 2, 4])))
        if rng.random() < 0.1 and snags:
            snags += [snags[-1] + 1 + j * 3 for j in range(1, 4)]
        busy = sorted(rng.sample(range(1, 25), rng.choice([0, 0, 1, 2, 3])))
        if rng.random() < 0.08:
            k = rng.randint(1, 8)
            busy = sorted(set(busy + [k, k + 1, k + 2]))
        cases.append({"stdin": stdin, "fixtures": _with_faults(fx, jams, stalls, snags, busy)})
    return cases
