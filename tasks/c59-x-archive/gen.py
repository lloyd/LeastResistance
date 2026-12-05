import random

from lr.libs import oracle

UPTO = "upto"
PAGE = 100
WIDTH = 10


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def event_key(eid):
    return f"e:{eid:0{WIDTH}d}"


def _publish(pu, p, source, value):
    tries = 0
    while True:
        tries += 1
        try:
            return p.pu_publish(source, value)
        except pu.Retryable:
            pass


def _drain(pu, p, kv, k, sub, tape, size):
    """One drain line: the text after "SUB: " and how many events it wrote."""
    try:
        p.pu_attach(sub, lambda ev: True)
    except pu.Error as e:
        return e.kind, 0
    try:
        try:
            k.open(tape)
        except kv.NotFound:
            k.create(tape)
    except kv.Error as e:
        return e.kind, 0
    if p.pu_dead_letters(sub, 0, 1):
        while True:
            try:
                p.pu_redrive(sub)
                break
            except pu.Retryable:
                pass
    try:
        watermark = k.get(tape, UPTO)
    except kv.NotFound:
        watermark = 0
    tail, after = 0, event_key(watermark)
    while True:
        page = k.scan(tape, "e:", after, PAGE)
        tail += len(page)
        if len(page) < PAGE:
            break
        after = page[-1][0]
    if tail:
        k.rewind(tape, k.records(tape) - tail)
    pending, after = [], 0
    while True:
        page = p.pu_pending(sub, after, PAGE)
        pending += page
        if len(page) < PAGE:
            break
        after = page[-1].id
    acked = 0
    if any(e.id <= watermark for e in pending):
        acked += p.pu_ack(sub, watermark)
    fresh = [e for e in pending if e.id > watermark]
    for i in range(0, len(fresh), size):
        chunk = fresh[i:i + size]
        for e in chunk:
            k.put(tape, event_key(e.id), e.value)
        watermark = chunk[-1].id
        k.put(tape, UPTO, watermark)
        acked += p.pu_ack(sub, watermark)
    return f"dropped {tail} wrote {len(fresh)} acked {acked} at {watermark}", len(fresh)


def solve(case):
    pu = oracle("pulse", case["fixtures"]["pulse"])
    p = pu.connect()
    kv = oracle("kvtape", case["fixtures"]["kvtape"])
    k = kv.connect()
    lines = [x.split() for x in case["stdin"].splitlines() if x.strip()]
    size = int(lines[0][1])
    source = lines[1][1]
    out, total = [], 0
    for _, sub, tape in lines[2:]:
        sid = int(sub)
        text, wrote = _drain(pu, p, kv, k, sid, tape, size)
        out.append(f"{sub}: {text}")
        total += wrote
        if wrote:
            try:
                out.append(f"notified {_publish(pu, p, source, wrote)}")
            except pu.Error as e:
                out.append(f"notify {e.kind}")
    out.append(f"archived {total}")
    return {"stdout": _lines(out), "state": {"pulse": p._dump(), "kvtape": k._dump()},
            "calls": {"pulse": p._calls, "kvtape": k._calls}}


class Store:
    """A pulse store and kvtape tapes in their dump formats, made consistent
    by playing out earlier runs of the archiver that stopped part way."""

    def __init__(self, rng, clock, next_event, streams, jams=()):
        self.rng = rng
        self.clock, self.next_event = clock, next_event
        self.streams = streams
        self.jams = dict(jams)
        self.subs = []
        self.tapes = {}
        self.used = set()

    def ids(self, n):
        free = [i for i in range(1, self.next_event) if i not in self.used]
        got = sorted(self.rng.sample(free, n))
        self.used.update(got)
        return got

    def sub(self, sid, stream, tape=None, archived=0, batch=3, unacked=False, tail=0, pending=0, dead=0, backlog=0,
            stall=0):
        """archived events went to the tape in batches of batch; with unacked
        the last batch was not acknowledged; tail events reached the tape
        without a watermark; pending, dead and backlog are newer still."""
        rng = self.rng
        evs = [(i, i * self.clock // self.next_event, rng.randint(-50, 99))
               for i in self.ids(archived + tail + pending + dead + backlog)]
        done, rest = evs[:archived], evs[archived:]
        lists = {"pending": [], "dead": [], "backlog": []}
        if tape is not None:
            log = self.tapes.setdefault(tape, [])
            last = []
            for i in range(0, len(done), batch):
                last = done[i:i + batch]
                log += [f"put {event_key(e[0])} {e[2]}" for e in last]
                log.append(f"put {UPTO} {last[-1][0]}")
            if unacked:
                lists["pending"] += last
            log += [f"put {event_key(e[0])} {e[2]}" for e in rest[:tail]]
            lists["pending"] += rest[:tail]
        else:
            rest = done + rest
        rest = rest[tail:] if tape is not None else rest
        rng.shuffle(rest)
        lists["pending"] += rest[:pending]
        lists["dead"] += rest[pending:pending + dead]
        lists["backlog"] += rest[pending + dead:]
        self.subs.append((sid, stream, stall, lists))

    def pulse(self):
        out = [f"clock {self.clock}", f"next_event {self.next_event}",
               f"next_sub {max([s[0] for s in self.subs] + [0]) + 1}"]
        out += [self.streams[n] for n in sorted(self.streams)]
        out += [f"jam {s} {n}" for s, n in sorted(self.jams.items()) if n]
        for sid, stream, stall, lists in sorted(self.subs):
            out.append(f"sub {sid} {stream}")
            if stall:
                out.append(f"stall {sid} {stall}")
            for k in ("pending", "dead", "backlog"):
                out += [f"{k} {sid} {i} {t} {v}" for i, t, v in sorted(lists[k])]
        return _lines(out)

    def kvtape(self):
        out = []
        for name in sorted(self.tapes):
            out.append(f"tape {name}")
            out += self.tapes[name]
        return _lines(out)

    def fixtures(self):
        return {"pulse": self.pulse(), "kvtape": self.kvtape()}


def _default():
    rng = random.Random("c59-x-archive")
    streams = {
        "clicks": "stream clicks source 41",
        "orders": "stream orders source 9",
        "audit": "stream audit source 3",
        "dbl": "stream dbl map 30 clicks 2 1",
        "both": "stream both merge 12 clicks audit",
    }
    s = Store(rng, clock=20, next_event=140, streams=streams, jams={"audit": 2})
    s.sub(2, "clicks", "clicks_log", archived=7, batch=3, unacked=True, tail=2, pending=2, dead=1, backlog=3)
    s.sub(3, "dbl", "dbl_log", archived=4, batch=2, pending=1, backlog=4, dead=2, stall=2)
    s.sub(4, "orders", None, pending=2, backlog=3)
    s.sub(5, "both", "both_log", archived=2, batch=2, unacked=True, backlog=2)
    s.sub(6, "audit", None, backlog=1)
    s.tapes["notes"] = ["put a 1", "put b 2", "del a"]
    return s


FIXTURES = _default().fixtures()


def _case(stdin, fixtures=None):
    return {"stdin": stdin, "fixtures": dict(fixtures or FIXTURES)}


def public():
    return [
        _case(_lines(["batch 3", "notify audit", "drain 2 clicks_log", "drain 3 dbl_log", "drain 4 orders_log"])),
        _case(_lines(["batch 2", "notify audit", "drain 5 both_log", "drain 6 audit_log", "drain 5 both_log",
                      "drain 9 lost_log", "drain 4 Bad"])),
        _case(_lines(["batch 100", "notify dbl", "drain 6 notes", "drain 4 x", "drain 2 clicks_log"])),
        _case(_lines(["batch 1", "notify orders", "drain 4 orders_log", "drain 2 clicks_log", "drain 3 dbl_log",
                      "drain 5 both_log", "drain 6 audit_log"])),
        _case(_lines(["batch 4", "notify nope", "drain 3 dbl_log", "drain 2 clicks_log"])),
    ]


_SOURCES = ["clicks", "temps", "orders", "pings", "trades", "sensor", "audit"]
_DERIVED = ["dbl", "evens", "trio", "calm", "both", "big", "odd", "neg", "tens", "pairs", "slow", "mix"]


def _streams(rng, clock):
    srcs = rng.sample(_SOURCES, rng.randint(1, 4))
    names, lines = list(srcs), {s: f"stream {s} source {rng.randint(0, 80)}" for s in srcs}
    for name in rng.sample(_DERIVED, rng.randint(0, 6)):
        kind = rng.choice(["map", "filter", "window", "debounce", "merge"])
        if kind == "merge" and len(names) < 2:
            kind = "map"
        par = rng.choice(names)
        if kind == "map":
            rest = f"{par} {rng.choice([-3, -1, 2, 3, 10])} {rng.randint(-20, 20)}"
        elif kind == "filter":
            m = rng.randint(2, 7)
            rest = f"{par} {m} {rng.randrange(m)}"
        elif kind == "window":
            size = rng.randint(2, 5)
            fill = rng.randrange(size)
            rest = f"{par} {size} {fill} {sum(rng.randint(-50, 99) for _ in range(fill))}"
        elif kind == "debounce":
            rest = f"{par} {rng.randint(1, 6)} 0 0"
        else:
            rest = " ".join(rng.sample(names, 2))
        lines[name] = f"stream {name} {kind} {rng.randint(0, 50)} {rest}"
        names.append(name)
    return srcs, names, lines


def hidden(rng):
    cases = []
    for n in range(45):
        clock = rng.randint(5, 60)
        srcs, names, streams = _streams(rng, clock)
        big = n >= 40
        s = Store(rng, clock=clock, next_event=rng.randint(300, 500) if not big else 2000, streams=streams,
                  jams={x: rng.randint(1, 3) for x in srcs if rng.random() < 0.3})
        subs = []
        sid = rng.randint(0, 9)
        for i in range(rng.randint(1, 2 if big else 6)):
            sid += rng.randint(1, 3)
            tape = f"log{sid}" if rng.random() < 0.75 or big else None
            scale = 70 if big else 6
            tail = rng.randint(0, 120 if big else 4) if rng.random() < 0.4 or big else 0
            s.sub(sid, rng.choice(names), tape, archived=rng.randint(0, scale) if tape else 0,
                  batch=rng.randint(1, 5), unacked=rng.random() < 0.4, tail=tail if tape else 0,
                  pending=rng.randint(0, scale), dead=rng.randint(0, 3) if rng.random() < 0.4 else 0,
                  backlog=rng.randint(0, scale), stall=rng.randint(1, 3) if rng.random() < 0.25 else 0)
            subs.append((sid, tape or f"log{sid}"))
        # The C port's save sorts its tape array, which UBSan rejects while the store holds no tape.
        for _ in range(rng.randint(0 if s.tapes else 1, 2)):
            s.tapes[rng.choice(["notes", "misc", "old"])] = [f"put k{j} {rng.randint(0, 9)}" for j in range(3)]
        rows = [f"batch {rng.choice([5, 10, 100] if big else [1, 2, 3, 5, 10, 100])}"]
        r = rng.random()
        rows.append(f"notify {rng.choice(srcs) if r < 0.9 else rng.choice(names + ['nope'])}")
        order = subs[:]
        rng.shuffle(order)
        for sid, tape in order:
            if rng.random() < 0.05:
                tape = rng.choice(["Bad", "x" * 17])
            rows.append(f"drain {sid} {tape}")
            if rng.random() < 0.05:
                rows.append(f"drain {sid} {tape}")
        if rng.random() < 0.1:
            rows.insert(rng.randint(2, len(rows)), f"drain {sid + 5} log{sid + 5}")
        cases.append(_case(_lines(rows), s.fixtures()))
    return cases
