import random

from lr.libs import oracle

PAGE = 100
BOOKINGS = 20
TRIES = 3
HORIZON = 100

MACHINES = ["press", "lathe", "mill", "drill", "saw", "kiln", "pump", "loom", "crane", "forge", "mixer", "dryer",
            "boiler", "router", "welder", "baler"]
RESOURCES = ["bay", "shop_a", "shop_b", "yard", "pit"]
OTHERS = ["audit", "staff", "clean", "tour"]
UNITS = [("h", 40), ("min", 25), ("s", 8), ("dh", 15), ("tck", 8)]


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _before_year(y):
    n = y - 1
    return 365 * n + n // 6 - n // 90


def _date_text(n):
    y = n // 365 + 1
    while _before_year(y) > n:
        y -= 1
    r = n - _before_year(y)
    return f"{y}.{r // 28 + 1:02d}.{r % 28 + 1:02d}"


class _Crash(Exception):
    """Stops an earlier run part way, as a crash would."""


class _Counted:
    """Forwards calls to a client, crashing the run before the call that
    would exceed its budget."""

    def __init__(self, run, target):
        self._run, self._target = run, target

    def __getattr__(self, name):
        fn = getattr(self._target, name)

        def call(*args):
            self._run.spend()
            return fn(*args)
        return call


class Run:
    """The workflow, driving one oracle client per library."""

    def __init__(self, fixtures, stdin, crash=None):
        self.qu, self.cr, self.kv = (oracle(x, fixtures[x]) for x in ("quant", "cronicle", "kvtape"))
        self.raw = (self.qu.connect(), self.cr.connect(), self.kv.connect())
        self.budget, self.spent, self.marks = crash, 0, []
        if crash is None:
            self.q, self.c, self.k = self.raw
        else:
            self.q, self.c, self.k = (_Counted(self, x) for x in self.raw)
        self.rows = [line.split() for line in stdin.splitlines() if line.strip()]
        self.lines = []
        self.held = {}
        self.counts = dict.fromkeys(["checked", "due", "booked", "adopted", "serviced", "retired"], 0)

    def spend(self):
        if self.spent == self.budget:
            raise _Crash()
        self.spent += 1

    def out(self, s):
        self.lines.append(s)

    def tape_get(self, key):
        try:
            return self.k.get(self.tape, key)
        except self.kv.NotFound:
            return None

    def bookings(self, res):
        """The resource's bookings from now on, read once per run, or the
        kind of failure that stopped the read."""
        if res not in self.held:
            got, since = [], self.now
            try:
                while True:
                    page = self.c.cr_bookings(res, since, self.now + HORIZON * 1000, BOOKINGS)
                    got += page
                    if len(page) < BOOKINGS:
                        break
                    since = page[-1].start + 1
                self.held[res] = got
            except self.cr.Error as e:
                self.held[res] = e.kind
        return self.held[res]

    def serviced(self, name, series):
        q = self.q
        try:
            length = q.qu_series_length(series)
        except self.qu.NotFound:
            length = 0
        self.k.put(self.tape, f"from:{name}", length)
        self.k.remove(self.tape, f"job:{name}")
        return length

    def usage(self, series, start, unit):
        """The total of the readings from start on and how many were odd."""
        q, qu = self.q, self.qu
        total, odd = qu.Quantity(0, unit), 0
        while True:
            try:
                page = q.qu_readings(series, start, PAGE)
            except qu.NotFound:
                return total, odd
            for r in page:
                try:
                    total = q.qu_add(total, r)
                    continue
                except qu.Inexact:
                    pass
                except qu.Overflow:
                    odd += 1
                    continue
                try:
                    total = q.qu_add(q.qu_convert(total, r.unit, "exact"), r)
                except (qu.Inexact, qu.Overflow):
                    odd += 1
            if len(page) < PAGE:
                return total, odd
            start += len(page)

    def save(self, name, total):
        for n in range(TRIES):
            try:
                self.q.qu_store(f"use_{name}", total)
                return ""
            except self.qu.Busy:
                if n == TRIES - 1:
                    return " unsaved busy"
            except self.qu.Error as e:
                return f" unsaved {e.kind}"

    def book(self, name, res, length):
        c, cr = self.c, self.cr
        held = self.bookings(res)
        if isinstance(held, str):
            return f"unbooked {held}"
        mine = [b for b in held if b.who == name]
        if mine:
            self.k.put(self.tape, f"job:{name}", mine[0].id)
            self.counts["adopted"] += 1
            return f"adopted {mine[0].id}"
        try:
            start = c.cr_first_fit(res, self.now, length)
        except cr.NotFound:
            return "unbooked full"
        except cr.Error as e:
            return f"unbooked {e.kind}"
        for n in range(TRIES):
            try:
                bid = c.cr_book(res, start, start + length, name)
                break
            except cr.Refused:
                if n == TRIES - 1:
                    return "unbooked refused"
            except cr.Error as e:
                return f"unbooked {e.kind}"
        self.marks.append(self.spent)
        held.append(cr.Booking(bid, res, start, start + length, name))
        self.k.put(self.tape, f"job:{name}", bid)
        self.counts["booked"] += 1
        return f"booked {bid}"

    def machine(self, name, series, res, amount, unit, length):
        q, qu, c, cr, kv = self.q, self.qu, self.c, self.cr, self.kv
        try:
            interval = q.qu_make(amount, unit)
        except qu.Error as e:
            return e.kind
        try:
            start = self.tape_get(f"from:{name}") or 0
            job = self.tape_get(f"job:{name}")
        except kv.Error as e:
            return e.kind
        if job is not None:
            try:
                b = c.cr_booking(job)
                if b.stop <= self.now:
                    start = self.serviced(name, series)
                    self.out(f"{name}: serviced {job}")
                    self.counts["serviced"] += 1
                    job = None
            except cr.NotFound:
                self.k.remove(self.tape, f"job:{name}")
                job = None
        try:
            total, odd = self.usage(series, start, interval.unit)
        except qu.Error as e:
            return e.kind
        due = q.qu_compare(total, interval) >= 0
        tail = (f" odd {odd}" if odd else "") + self.save(name, total)
        if job is not None:
            status = f"waiting {job}"
        elif not due:
            status = "ok"
        else:
            self.counts["due"] += 1
            status = self.book(name, res, length)
        self.counts["checked"] += 1
        return f"{status} {total.amount} {total.unit} of {interval.amount} {interval.unit}{tail}"

    def retire(self, name):
        c, cr, k, kv, q, qu = self.c, self.cr, self.k, self.kv, self.q, self.qu
        try:
            job = self.tape_get(f"job:{name}")
        except kv.Error as e:
            return e.kind
        text = "retired"
        if job is not None:
            try:
                c.cr_cancel(job)
                text += f" cancelled {job}"
            except cr.NotFound:
                pass
            for held in self.held.values():
                if not isinstance(held, str):
                    held[:] = [b for b in held if b.id != job]
            k.remove(self.tape, f"job:{name}")
        try:
            k.remove(self.tape, f"from:{name}")
        except kv.NotFound:
            pass
        for n in range(TRIES):
            try:
                q.qu_clear(f"use_{name}")
                break
            except qu.NotFound:
                break
            except qu.Busy:
                if n == TRIES - 1:
                    text += " unsaved busy"
            except qu.Error as e:
                text += f" unsaved {e.kind}"
                break
        self.counts["retired"] += 1
        return text

    def go(self):
        k, kv = self.k, self.kv
        self.tape = self.rows[0][1]
        try:
            try:
                k.open(self.tape)
            except kv.NotFound:
                k.create(self.tape)
        except kv.Error as e:
            self.out(f"tape: {e.kind}")
            return
        try:
            self.now = self.c.cr_day_number(self.c.cr_parse_date(self.rows[1][1])) * 1000
        except self.cr.Error as e:
            self.out(f"today: {e.kind}")
            return
        for f in self.rows[2:]:
            if f[0] == "machine":
                self.out(f"{f[1]}: {self.machine(f[1], f[2], f[3], int(f[4]), f[5], int(f[6]))}")
            else:
                self.out(f"{f[1]}: {self.retire(f[1])}")
        records, size = k.records(self.tape), k.size(self.tape)
        if records > 2 * size:
            self.out(f"compacted {k.compact(self.tape)}")
        n = self.counts
        self.out(f"checked {n['checked']} due {n['due']} booked {n['booked']} adopted {n['adopted']} "
                 f"serviced {n['serviced']} retired {n['retired']}")

    def result(self):
        q, c, k = self.raw
        return {"stdout": _lines(self.lines), "state": {"quant": q._dump(), "cronicle": c._dump(), "kvtape": k._dump()},
                "calls": {"quant": q._calls, "cronicle": c._calls, "kvtape": k._calls}}


def solve(case):
    r = Run(case["fixtures"], case["stdin"])
    r.go()
    return r.result()


_QU = oracle("quant", "")


class Fleet:
    """Machines with meter series in quant, a cronicle calendar and the
    stores' text, grown run by run as the fleet works."""

    def __init__(self, rng, first_day, machines, resources, busy=0.4):
        self.rng = rng
        self.machines = machines
        qu = oracle("quant", "unit dh time 360 1\nunit tck time 3 2\n")
        self.q = qu.connect()
        cr = oracle("cronicle", "")
        self.c = c = cr.connect()
        for name in resources:
            opens = rng.choice([0, 100, 200])
            closes = rng.choice([1000, 900, 800])
            c.cr_add_resource(name, opens, closes)
            for w in rng.sample(range(9), rng.choice([0, 1, 2])):
                c.cr_set_rest(name, w, True)
        for name in resources:
            for n in range(first_day, first_day + 60):
                if rng.random() > busy:
                    continue
                for _ in range(rng.randint(1, 3)):
                    a = n * 1000 + rng.randint(0, 19) * 50
                    try:
                        c.cr_book(name, a, a + rng.choice([50, 100, 200, 300]), rng.choice(OTHERS))
                    except cr.Error:
                        pass
        self.kv = ["tape misc", "put k1 1"]

    def work(self, n):
        """Each machine logs about n readings of usage."""
        rng = self.rng
        for m in self.machines:
            if m.get("idle"):
                continue
            for _ in range(rng.randint(n // 2, n)):
                unit = rng.choices([u for u, _ in UNITS], [w for _, w in UNITS])[0]
                per_hour = {"h": 1, "min": 60, "s": 3600, "dh": 10, "tck": 2400}[unit]
                amount = rng.randint(1, 4 * per_hour) if rng.random() < 0.5 else rng.randint(1, 3) * per_hour
                self.q.qu_record(m["series"], _QU.Quantity(amount, unit))

    def fixtures(self):
        return {"quant": self.q._dump(), "cronicle": _strip(self.c._dump(), "tries "), "kvtape": _lines(self.kv)}

    def take(self, fx):
        """Continues from stores an earlier run left."""
        self.q = oracle("quant", fx["quant"]).connect()
        self.c = oracle("cronicle", fx["cronicle"]).connect()
        self.kv = fx["kvtape"].splitlines()


def _strip(text, prefix):
    return "".join(line + "\n" for line in text.splitlines() if not line.startswith(prefix))


def _earlier(fixtures, stdin, crash):
    r = Run(fixtures, stdin, crash)
    try:
        r.go()
    except _Crash:
        pass
    q, c, k = r.raw
    return {"quant": q._dump(), "cronicle": _strip(c._dump(), "tries "), "kvtape": k._dump()}


def _crash_point(rng, fixtures, stdin):
    """A call count part way through a run: often just after a booking,
    where a crash leaves a booking the tape does not know."""
    r = Run(fixtures, stdin, 10**9)
    r.go()
    if r.marks and rng.random() < 0.4:
        return rng.choice(r.marks)
    return rng.randint(1, max(1, r.spent - 1))


def _stdin(tape, today, rows):
    return _lines([f"tape {tape}", f"today {today}"] + rows)


def _machine_row(m):
    return f"machine {m['name']} {m['series']} {m['res']} {m['every'][0]} {m['every'][1]} {m['length']}"


def _with_faults(fx, jams=(), flaky=()):
    fx = dict(fx)
    fx["quant"] += _lines([f"jam {r} {n}" for r, n in jams])
    fx["cronicle"] += _lines([f"flaky {r} {n}" for r, n in flaky])
    return fx


CRASH = 114


def _default():
    rng = random.Random("d19-x-service")
    day0 = 414 * 365 + 100
    machines = [
        {"name": "press", "series": "press_hours", "res": "bay", "every": (12, "h"), "length": 300},
        {"name": "lathe", "series": "lathe_hours", "res": "bay", "every": (600, "min"), "length": 200},
        {"name": "mill", "series": "mill_hours", "res": "shop_a", "every": (9, "h"), "length": 400},
        {"name": "saw", "series": "saw_hours", "res": "shop_a", "every": (40, "h"), "length": 100},
        {"name": "kiln", "series": "kiln_temp", "res": "yard", "every": (5, "h"), "length": 300, "idle": True},
        {"name": "pump", "series": "pump_hours", "res": "bay", "every": (8, "h"), "length": 250},
    ]
    fleet = Fleet(rng, day0, machines, ["bay", "shop_a"], busy=0.5)
    fleet.q.qu_record("kiln_temp", _QU.Quantity(450, "m"))
    fleet.work(8)
    rows = [_machine_row(m) for m in machines]
    stdin0 = _stdin("fleet", _date_text(day0), rows)
    fleet.take(_earlier(fleet.fixtures(), stdin0, None))
    fleet.work(6)
    today = _date_text(day0 + 6)
    inputs = [
        _stdin("fleet", today, rows),
        _stdin("fleet", _date_text(day0), rows),
        _stdin("fleet", today, rows[:3] + ["decommission pump", "decommission drill"] + rows[3:4]),
        _stdin("fresh", today, rows[2:5] + ["machine Big big_hours bay 5 h 100", "machine drill drill_hours nope 1 h 50"]),
        _stdin("fleet", "414.15.01", rows),
    ]
    fleet.take(_earlier(fleet.fixtures(), inputs[1], CRASH))
    fleet.work(3)
    fx = _with_faults(fleet.fixtures(), jams=[("use_mill", 2), ("use_saw", 3)],
                      flaky=[("bay", 1), ("bay", 3), ("shop_a", 1), ("shop_a", 2), ("shop_a", 3)])
    return fx, inputs


FIXTURES, INPUTS = _default()


def public():
    return [{"stdin": s, "fixtures": dict(FIXTURES)} for s in INPUTS]


def _machines(rng, n, resources):
    names = rng.sample(MACHINES, n)
    out = []
    for name in names:
        unit = rng.choice(["h", "h", "min", "dh", "s", "tck"])
        per_hour = {"h": 1, "min": 60, "s": 3600, "dh": 10, "tck": 2400}[unit]
        out.append({"name": name, "series": f"{name}_{rng.choice(['hours', 'meter', 'log'])}",
                    "res": rng.choice(resources), "every": (rng.randint(3, 15) * per_hour, unit),
                    "length": rng.choice([50, 100, 200, 300, 400, 900])})
    return out


def hidden(rng):
    cases = []
    for n in range(40):
        big = n >= 34
        day0 = rng.choice([17, 180, 414, 1080]) * 365 + rng.randint(0, 300)
        resources = rng.sample(RESOURCES, rng.randint(1, 3))
        machines = _machines(rng, rng.randint(3, 7) if not big else rng.randint(12, 16), resources)
        fleet = Fleet(rng, day0, machines, resources, busy=rng.choice([0.2, 0.4, 0.7]))
        if rng.random() < 0.2:
            m = rng.choice(machines)
            fleet.q.qu_record(m["series"], _QU.Quantity(rng.randint(1, 99), "km"))
            m["idle"] = True
        rows = [_machine_row(m) for m in machines]
        tape = rng.choice(["fleet", "service", "plant_log"])
        day = day0
        for _ in range(rng.randint(0, 3)):
            fleet.work(rng.randint(2, 6) if not big else rng.randint(2, 4))
            fleet.take(_earlier(fleet.fixtures(), _stdin(tape, _date_text(day), rows), None))
            day += rng.randint(0, 4)
        fleet.work(rng.randint(2, 6) if not big else 3)
        today = _date_text(day + rng.randint(0, 3))
        order = rows[:]
        rng.shuffle(order)
        for m in rng.sample(machines, rng.randint(0, 2)):
            order.insert(rng.randint(0, len(order)), f"decommission {m['name']}")
        r = rng.random()
        if r < 0.05:
            order.insert(rng.randint(0, len(order)), "machine Bad bad_hours bay 5 h 100")
        elif r < 0.1:
            order.insert(rng.randint(0, len(order)), f"machine a_far_too_long_name x_hours {resources[0]} 5 h 100")
        elif r < 0.13:
            order.insert(rng.randint(0, len(order)), f"machine odd odd_hours {resources[0]} 5 yr 100")
        elif r < 0.16:
            order.insert(rng.randint(0, len(order)), f"machine ghost ghost_hours nowhere 1 h 100")
        elif r < 0.19:
            order.insert(rng.randint(0, len(order)), f"machine long long_hours {resources[0]} 1 h 1200")
        if rng.random() < 0.05:
            order.append("decommission Bad")
        if not big and rng.random() < 0.04:
            tape = "Bad"
        if not big and rng.random() < 0.03:
            today = "1.14.03"
        stdin = _stdin(tape, today, order)
        if rng.random() < 0.6:
            fleet.take(_earlier(fleet.fixtures(), stdin, _crash_point(rng, fleet.fixtures(), stdin)))
            if rng.random() < 0.5:
                fleet.work(2)
        jams = [(f"use_{m['name']}", rng.randint(1, 3)) for m in machines if rng.random() < 0.15]
        flaky = []
        for res in resources:
            k = 0
            while k < 3 * len(machines):
                k += 1
                if rng.random() < rng.choice([0.0, 0.2, 0.4]):
                    run = rng.choice([1, 1, 2, 3])
                    flaky += [(res, k + i) for i in range(run)]
                    k += run
        fx = fleet.fixtures()
        if rng.random() < 0.1:
            m = rng.choice(machines)
            fx["quant"] += f"register use_{m['name']} 0 h sealed\n"
        cases.append({"stdin": stdin, "fixtures": _with_faults(fx, jams, flaky)})
    return cases
