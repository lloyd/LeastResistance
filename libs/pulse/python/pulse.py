"""pulse: event streams on a virtual clock. See pulse.md."""
import re
from collections import namedtuple

_FIXTURE = "pulse_fixture.txt"
_STATE = "pulse_state.txt"
_NAME = re.compile(r"[a-z0-9_]{1,16}")
_LIM = 10**12
_MAX = 100

Event = namedtuple("Event", "id tick value")


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Retryable(Error):
    kind = "retryable"


class _Stream:
    def __init__(self, kind, parents, a=0, b=0, emitted=0):
        self.kind = kind
        self.parents = parents
        self.a, self.b = a, b
        self.emitted = emitted
        # Window: values seen and their sum. Debounce: due tick (0 = idle) and held value.
        self.c, self.d = 0, 0


class _Sub:
    def __init__(self, stream):
        self.stream = stream
        self.cb = None
        self.pending, self.dead, self.backlog = [], [], []
        self.stall = 0


def _clamp(v):
    return max(-_LIM, min(_LIM, v))


def _insert(lst, ev):
    i = len(lst)
    while i > 0 and lst[i - 1].id > ev.id:
        i -= 1
    lst.insert(i, ev)


def _page(lst, after, limit):
    if not isinstance(limit, int) or not 1 <= limit <= 100:
        raise Invalid(f"bad limit {limit!r}")
    return [e for e in lst if e.id > after][:limit]


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


class Client:
    def __init__(self, fixture, save):
        self._clock, self._next_event, self._next_sub = 0, 1, 1
        self._streams, self._subs, self._jam = {}, {}, {}
        self._schedule = []
        self._save_to = save
        self._calls = 0
        self._busy = False
        self._emits = 0
        self._parse(fixture)

    def _parse(self, text):
        for line in text.splitlines():
            f = line.split()
            if not f:
                continue
            k = f[0]
            if k == "clock":
                self._clock = int(f[1])
            elif k == "next_event":
                self._next_event = int(f[1])
            elif k == "next_sub":
                self._next_sub = int(f[1])
            elif k == "stream":
                name, kind, emitted = f[1], f[2], int(f[3])
                if kind == "source":
                    s = _Stream(kind, [], emitted=emitted)
                elif kind == "merge":
                    s = _Stream(kind, [f[4], f[5]], emitted=emitted)
                else:
                    s = _Stream(kind, [f[4]], int(f[5]), int(f[6]) if kind in ("map", "filter") else 0, emitted)
                    if kind in ("window", "debounce"):
                        s.c, s.d = int(f[6]), int(f[7])
                self._streams[name] = s
            elif k == "at":
                self._schedule.append((int(f[1]), f[2], int(f[3])))
            elif k == "jam":
                self._jam[f[1]] = int(f[2])
            elif k == "sub":
                self._subs[int(f[1])] = _Sub(f[2])
            elif k == "stall":
                self._subs[int(f[1])].stall = int(f[2])
            elif k in ("pending", "dead", "backlog"):
                sub = self._subs[int(f[1])]
                getattr(sub, k).append(Event(int(f[2]), int(f[3]), int(f[4])))
        self._schedule.sort(key=lambda e: (e[0], e[1]))
        for sub in self._subs.values():
            for lst in (sub.pending, sub.dead, sub.backlog):
                lst.sort()

    def _dump(self):
        out = [f"clock {self._clock}", f"next_event {self._next_event}", f"next_sub {self._next_sub}"]
        for name in sorted(self._streams):
            s = self._streams[name]
            line = f"stream {name} {s.kind} {s.emitted}"
            if s.kind in ("map", "filter"):
                line += f" {s.parents[0]} {s.a} {s.b}"
            elif s.kind in ("window", "debounce"):
                line += f" {s.parents[0]} {s.a} {s.c} {s.d}"
            elif s.kind == "merge":
                line += f" {s.parents[0]} {s.parents[1]}"
            out.append(line)
        for name in sorted(self._jam):
            if self._jam[name] > 0:
                out.append(f"jam {name} {self._jam[name]}")
        for tick, src, value in self._schedule:
            out.append(f"at {tick} {src} {value}")
        for sid in sorted(self._subs):
            sub = self._subs[sid]
            out.append(f"sub {sid} {sub.stream}")
            if sub.stall > 0:
                out.append(f"stall {sid} {sub.stall}")
            for k in ("pending", "dead", "backlog"):
                for e in getattr(sub, k):
                    out.append(f"{k} {sid} {e.id} {e.tick} {e.value}")
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            if self._busy:
                raise Conflict("called from inside a callback")
            return fn()
        finally:
            if self._save_to and not self._busy:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    @staticmethod
    def _name(name):
        if not isinstance(name, str) or not _NAME.fullmatch(name):
            raise Invalid(f"bad stream name {name!r}")

    def _stream(self, name):
        self._name(name)
        if name not in self._streams:
            raise NotFound(f"no stream {name}")
        return self._streams[name]

    def _source(self, name):
        s = self._stream(name)
        if s.kind != "source":
            raise Invalid(f"{name} is not a source")
        return s

    def _sub(self, sid):
        if not _is_int(sid) or sid not in self._subs:
            raise NotFound(f"no subscription {sid!r}")
        return self._subs[sid]

    @staticmethod
    def _value(v):
        if not _is_int(v) or not -_LIM <= v <= _LIM:
            raise Invalid(f"bad value {v!r}")

    def _call_back(self, sub, ev):
        self._busy = True
        try:
            ok = sub.cb(ev) is True
        finally:
            self._busy = False
        _insert(sub.pending if ok else sub.dead, ev)
        return ok

    def _emit(self, name, value):
        s = self._streams[name]
        ev = Event(self._next_event, self._clock, value)
        self._next_event += 1
        s.emitted += 1
        self._emits += 1
        for sid in sorted(self._subs):
            sub = self._subs[sid]
            if sub.stream != name:
                continue
            if sub.cb is None:
                sub.backlog.append(ev)
            else:
                self._call_back(sub, ev)
        for child in sorted(n for n, c in self._streams.items() if name in c.parents):
            self._feed(child, value)

    def _feed(self, name, v):
        s = self._streams[name]
        if s.kind == "map":
            self._emit(name, _clamp(v * s.a + s.b))
        elif s.kind == "filter":
            if v % s.a == s.b:
                self._emit(name, v)
        elif s.kind == "window":
            s.c += 1
            s.d += v
            if s.c == s.a:
                total = _clamp(s.d)
                s.c, s.d = 0, 0
                self._emit(name, total)
        elif s.kind == "debounce":
            s.c, s.d = self._clock + s.a, v
        else:
            self._emit(name, v)

    def _due(self):
        ticks = [s.c for s in self._streams.values() if s.kind == "debounce" and s.c > 0]
        if self._schedule:
            ticks.append(self._schedule[0][0])
        return min(ticks) if ticks else None

    def _run_to(self, target):
        self._emits = 0
        while True:
            t = self._due()
            if t is None or t > target:
                break
            self._clock = t
            for name in sorted(n for n, s in self._streams.items() if s.kind == "debounce"):
                s = self._streams[name]
                if s.c == t:
                    v = s.d
                    s.c, s.d = 0, 0
                    self._emit(name, v)
            while self._schedule and self._schedule[0][0] == t:
                _, src, value = self._schedule.pop(0)
                self._emit(src, value)
        self._clock = target
        return self._emits

    def @@pu_now(self):
        return self._run(lambda: self._clock)

    def @@pu_advance(self, «ticks»):
        def go():
            if not _is_int(ticks) or ticks < 0 or self._clock + ticks > _LIM:
                raise Invalid(f"bad ticks {ticks!r}")
            return self._run_to(self._clock + ticks)
        return self._run(go)

    def @@pu_advance_to(self, «tick»):
        def go():
            if not _is_int(tick) or not self._clock <= tick <= _LIM:
                raise Invalid(f"bad tick {tick!r}")
            return self._run_to(tick)
        return self._run(go)

    def @@pu_next_due(self):
        def go():
            t = self._due()
            if t is None:
                raise NotFound("nothing is due")
            return t
        return self._run(go)

    def @@pu_open_source(self, «name»):
        def go():
            self._name(name)
            if name in self._streams:
                raise Conflict(f"stream {name} exists")
            if len(self._streams) >= _MAX:
                raise Conflict("too many streams")
            self._streams[name] = _Stream("source", [])
        return self._run(go)

    def @@pu_publish(self, «source, value»):
        def go():
            self._source(source)
            self._value(value)
            if self._jam.get(source, 0) > 0:
                self._jam[source] -= 1
                raise Retryable(f"source {source} is jammed")
            eid = self._next_event
            self._emit(source, value)
            return eid
        return self._run(go)

    def @@pu_schedule(self, «source, tick, value»):
        def go():
            self._source(source)
            if not _is_int(tick) or not self._clock < tick <= _LIM:
                raise Invalid(f"bad tick {tick!r}")
            self._value(value)
            i = len(self._schedule)
            while i > 0 and (self._schedule[i - 1][0], self._schedule[i - 1][1]) > (tick, source):
                i -= 1
            self._schedule.insert(i, (tick, source, value))
        return self._run(go)

    def @@pu_scheduled(self, «source, start, limit»):
        def go():
            self._source(source)
            if not _is_int(start) or start < 0:
                raise Invalid(f"bad start {start!r}")
            if not _is_int(limit) or not 1 <= limit <= 100:
                raise Invalid(f"bad limit {limit!r}")
            mine = [(t, v) for t, s, v in self._schedule if s == source]
            return mine[start:start + limit]
        return self._run(go)

    def @@pu_cancel_scheduled(self, «source, tick»):
        def go():
            self._source(source)
            before = len(self._schedule)
            self._schedule = [e for e in self._schedule if not (e[1] == source and e[0] == tick)]
            return before - len(self._schedule)
        return self._run(go)

    def _derive(self, name, parents, kind, check, a=0, b=0):
        self._name(name)
        for p in parents:
            self._name(p)
        for p in parents:
            self._stream(p)
        if name in self._streams:
            raise Conflict(f"stream {name} exists")
        check()
        if len(self._streams) >= _MAX:
            raise Conflict("too many streams")
        self._streams[name] = _Stream(kind, list(parents), a, b)

    def @@pu_map(self, «name, parent, factor, offset»):
        def check():
            if not _is_int(factor) or not -1000 <= factor <= 1000:
                raise Invalid(f"bad factor {factor!r}")
            self._value(offset)
        return self._run(lambda: self._derive(name, [parent], "map", check, factor, offset))

    def @@pu_filter(self, «name, parent, modulus, remainder»):
        def check():
            if not _is_int(modulus) or not 1 <= modulus <= 1000:
                raise Invalid(f"bad modulus {modulus!r}")
            if not _is_int(remainder) or not 0 <= remainder < modulus:
                raise Invalid(f"bad remainder {remainder!r}")
        return self._run(lambda: self._derive(name, [parent], "filter", check, modulus, remainder))

    def @@pu_window(self, «name, parent, size»):
        def check():
            if not _is_int(size) or not 1 <= size <= 100:
                raise Invalid(f"bad size {size!r}")
        return self._run(lambda: self._derive(name, [parent], "window", check, size))

    def @@pu_debounce(self, «name, parent, quiet»):
        def check():
            if not _is_int(quiet) or not 1 <= quiet <= 1000:
                raise Invalid(f"bad quiet {quiet!r}")
        return self._run(lambda: self._derive(name, [parent], "debounce", check, quiet))

    def @@pu_merge(self, «name, left, right»):
        def check():
            if left == right:
                raise Invalid("a merge needs two different parents")
        return self._run(lambda: self._derive(name, [left, right], "merge", check))

    def @@pu_streams(self):
        return self._run(lambda: sorted(self._streams))

    def @@pu_kind(self, «stream»):
        return self._run(lambda: self._stream(stream).kind)

    def @@pu_parents(self, «stream»):
        return self._run(lambda: list(self._stream(stream).parents))

    def @@pu_children(self, «stream»):
        def go():
            self._stream(stream)
            return sorted(n for n, s in self._streams.items() if stream in s.parents)
        return self._run(go)

    def @@pu_emitted(self, «stream»):
        return self._run(lambda: self._stream(stream).emitted)

    def @@pu_drop_stream(self, «stream»):
        def go():
            self._stream(stream)
            if any(stream in s.parents for s in self._streams.values()):
                raise Conflict(f"streams are derived from {stream}")
            if any(sub.stream == stream for sub in self._subs.values()):
                raise Conflict(f"{stream} has subscriptions")
            del self._streams[stream]
            self._jam.pop(stream, None)
            self._schedule = [e for e in self._schedule if e[1] != stream]
        return self._run(go)

    def @@pu_subscribe(self, «stream, callback»):
        def go():
            self._stream(stream)
            if len(self._subs) >= _MAX:
                raise Conflict("too many subscriptions")
            sid = self._next_sub
            self._next_sub += 1
            sub = _Sub(stream)
            sub.cb = callback
            self._subs[sid] = sub
            return sid
        return self._run(go)

    def @@pu_unsubscribe(self, «sub»):
        def go():
            s = self._sub(sub)
            if s.pending or s.dead or s.backlog:
                raise Conflict(f"subscription {sub} still holds events")
            del self._subs[sub]
        return self._run(go)

    def @@pu_attach(self, «sub, callback»):
        def go():
            s = self._sub(sub)
            if s.cb is not None:
                raise Conflict(f"subscription {sub} is attached")
            s.cb = callback
            backlog, s.backlog = s.backlog, []
            return sum(self._call_back(s, ev) for ev in backlog)
        return self._run(go)

    def @@pu_detach(self, «sub»):
        def go():
            s = self._sub(sub)
            if s.cb is None:
                raise Conflict(f"subscription {sub} is detached")
            s.cb = None
        return self._run(go)

    def @@pu_subscriptions(self):
        return self._run(lambda: sorted(self._subs))

    def @@pu_target(self, «sub»):
        return self._run(lambda: self._sub(sub).stream)

    def @@pu_attached(self, «sub»):
        return self._run(lambda: self._sub(sub).cb is not None)

    def @@pu_pending(self, «sub, after, limit»):
        return self._run(lambda: _page(self._sub(sub).pending, after, limit))

    def @@pu_ack(self, «sub, through»):
        def go():
            s = self._sub(sub)
            before = len(s.pending)
            s.pending = [e for e in s.pending if e.id > through]
            return before - len(s.pending)
        return self._run(go)

    def @@pu_nack(self, «sub, event»):
        def go():
            s = self._sub(sub)
            hit = [e for e in s.pending if e.id == event]
            if not hit:
                raise NotFound(f"event {event!r} is not pending")
            s.pending.remove(hit[0])
            _insert(s.dead, hit[0])
        return self._run(go)

    def @@pu_dead_letters(self, «sub, after, limit»):
        return self._run(lambda: _page(self._sub(sub).dead, after, limit))

    def @@pu_redrive(self, «sub»):
        def go():
            s = self._sub(sub)
            if s.cb is None:
                raise Conflict(f"subscription {sub} is detached")
            if s.stall > 0:
                s.stall -= 1
                raise Retryable(f"subscription {sub} is stalled")
            dead, s.dead = s.dead, []
            return sum(self._call_back(s, ev) for ev in dead)
        return self._run(go)

    def @@pu_purge(self, «sub»):
        def go():
            s = self._sub(sub)
            n, s.dead = len(s.dead), []
            return n
        return self._run(go)

    def @@pu_backlog(self, «sub, after, limit»):
        return self._run(lambda: _page(self._sub(sub).backlog, after, limit))

    def @@pu_skip_backlog(self, «sub»):
        def go():
            s = self._sub(sub)
            n, s.backlog = len(s.backlog), []
            return n
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
