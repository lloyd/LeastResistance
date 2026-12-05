from lr.libs import oracle

def _before_year(y):
    n = y - 1
    return 365 * n + n // 6 - n // 90


def _long(y):
    return y % 6 == 0 and y % 90 != 0


def _day(y, m, d):
    return _before_year(y) + (m - 1) * 28 + d - 1


def _date(n):
    y = n // 365 + 1
    while _before_year(y) > n:
        y -= 1
    r = n - _before_year(y)
    return y, r // 28 + 1, r % 28 + 1


def _weekday(n):
    y, m, d = _date(n)
    return None if m == 14 else (364 * (y - 1) + (m - 1) * 28 + d - 1) % 9


def _text(n):
    y, m, d = _date(n)
    return f"{y}.{m:02d}.{d:02d}"


class _Store:
    """A store built the way the library would hold it, written in its dump format."""

    def __init__(self):
        self.holidays = {}
        self.res = {}
        self.bookings = []
        self.next = 1

    def resource(self, name, opens, closes, rest=()):
        self.res[name] = {"open": opens, "close": closes, "rest": sorted(rest), "blackouts": [], "flaky": [], "tries": 0}

    def closed(self, name, n):
        y, m, d = _date(n)
        hol = (f"{y}.{m:02d}.{d:02d}" in self.holidays) or (f"{m:02d}.{d:02d}" in self.holidays)
        return hol or _weekday(n) in self.res[name]["rest"]

    def free(self, name, a, b):
        r = self.res[name]
        n = a // 1000
        if (b - 1) // 1000 != n or a % 1000 < r["open"] or b - n * 1000 > r["close"] or self.closed(name, n):
            return False
        busy = r["blackouts"] + [(s, e) for _, rn, s, e, _ in self.bookings if rn == name]
        return all(not (s < b and a < e) for s, e in busy)

    def book(self, name, a, b, who):
        self.bookings.append((self.next, name, a, b, who))
        self.next += 1
        return self.next - 1

    def text(self):
        out = [f"next {self.next}"]
        out += sorted(f"holiday {k} {v}" for k, v in self.holidays.items())
        for name in sorted(self.res):
            r = self.res[name]
            out.append(f"resource {name} {r['open']} {r['close']}" + "".join(f" {w}" for w in r["rest"]))
            out += [f"blackout {name} {a} {b}" for a, b in sorted(r["blackouts"])]
            out += [f"flaky {name} {n}" for n in sorted(r["flaky"])]
            if r["tries"]:
                out.append(f"tries {name} {r['tries']}")
            out += [f"booking {i} {name} {a} {b} {w}" for i, _, a, b, w in
                    sorted((x for x in self.bookings if x[1] == name), key=lambda x: x[2])]
        return "".join(x + "\n" for x in out)


_RES = ["hall", "lab", "kiln", "dock", "loom", "vat", "bench_2", "studio"]
_WHO = ["ana", "bo", "cy", "dee", "eli", "fay", "gus", "hal"]
_HOL = ["harvest", "thaw", "ember", "quiet", "lanterns", "founding", "foldfeast"]
_YEARS = [17, 18, 179, 180, 414, 415, 1080, 2022]


def _random_store(rng, days=None, density=0.6):
    """A random consistent store around the turn of a year, with the days it covers."""
    y = rng.choice(_YEARS)
    first = _day(y, 13, rng.randint(1, 20))
    days = days or rng.randint(20, 45)
    span = range(first, first + days)
    st = _Store()
    for _ in range(rng.randint(0, 3)):
        m = rng.choice([14, 14, 13, 1, rng.randint(1, 13)])
        d = rng.randint(1, 2) if m == 14 else rng.randint(1, 28)
        st.holidays[f"{m:02d}.{d:02d}"] = rng.choice(_HOL)
    for _ in range(rng.randint(0, 3)):
        n = rng.choice(span)
        k = _text(n)
        y2, m2, d2 = _date(n)
        if f"{m2:02d}.{d2:02d}" not in st.holidays:
            st.holidays[k] = rng.choice(_HOL)
    for name in sorted(rng.sample(_RES, rng.randint(2, 4))):
        opens = rng.choice([0, 0, 50, 100, 150, 200, 300, 333])
        closes = rng.choice([1000, 1000, 900, 750, 800, opens + 400, 999])
        closes = max(closes, opens + 200)
        st.resource(name, opens, min(closes, 1000), rng.sample(range(9), rng.randint(0, 3)))
    for name in sorted(st.res):
        r = st.res[name]
        for _ in range(rng.choice([0, 0, 1, 2])):
            n = rng.choice(span)
            a = n * 1000 + rng.randint(0, 900)
            b = a + rng.randint(30, 2500)
            if all(not (s < b and a < e) for s, e in r["blackouts"]):
                r["blackouts"].append((a, b))
        for n in span:
            if rng.random() > density:
                continue
            for _ in range(rng.randint(1, 4)):
                ln = rng.choice([10, 25, 50, 60, 100, 120, 150, 200, 300])
                if rng.random() < 0.15:
                    a = n * 1000 + r["close"] - ln
                else:
                    a = n * 1000 + rng.randint(r["open"], max(r["open"], r["close"] - ln))
                if st.free(name, a, a + ln):
                    st.book(name, a, a + ln, rng.choice(_WHO))
    st.next += rng.randint(0, 3)
    return st, span


def _default():
    st = _Store()
    st.holidays.update({"14.01": "foldfeast", "05.12": "harvest", "414.13.25": "founding"})
    st.resource("hall", 100, 900, [8])
    st.resource("kiln", 250, 750, [3, 4])
    st.resource("lab", 0, 1000)
    st.res["kiln"]["blackouts"].append((_day(414, 13, 22) * 1000 + 250, _day(414, 13, 22) * 1000 + 350))
    for y, m, d, name, a, b, who in [
        (414, 13, 20, "hall", 150, 220, "ana"), (414, 13, 20, "hall", 500, 600, "bo"),
        (414, 13, 21, "hall", 100, 250, "cy"), (414, 14, 2, "hall", 400, 460, "ana"),
        (415, 1, 1, "hall", 750, 900, "dee"), (414, 13, 20, "lab", 900, 1000, "bo"),
        (414, 13, 21, "lab", 0, 50, "ana"), (414, 13, 26, "lab", 630, 700, "cy"),
        (414, 14, 2, "lab", 950, 1000, "dee"), (414, 13, 20, "kiln", 250, 400, "ana"),
        (414, 13, 21, "kiln", 450, 500, "bo"), (414, 13, 26, "kiln", 300, 330, "cy"),
    ]:
        st.book(name, _day(y, m, d) * 1000 + a, _day(y, m, d) * 1000 + b, who)
    for d in range(1, 29):
        n = _day(414, 5, d)
        if not st.closed("hall", n):
            st.book("hall", n * 1000 + 300, n * 1000 + 340, "ed")
    return st.text()


FIXTURE = _default()


def solve(case):
    lib = oracle("cronicle", case["fixtures"]["cronicle"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        f = line.split()
        if len(f) != 3:
            continue
        res, a, b = f
        try:
            first = c.cr_parse_date(a)
            last = c.cr_parse_date(b)
        except lib.Invalid:
            out.append("bad date")
            continue
        since, till = c.cr_stamp(first, 0), c.cr_stamp(last, 999) + 1
        if till < since:
            out.append("bad range")
            continue
        rows, at = [], since
        try:
            while True:
                page = c.cr_bookings(res, at, till, 20)
                rows += page
                if len(page) < 20:
                    break
                at = page[-1].start + 1
        except (lib.NotFound, lib.Invalid):
            out.append("no such resource")
            continue
        for bk in rows:
            day = c.cr_stamp_date(bk.start)
            base = bk.start - bk.start % 1000
            try:
                wd = f"w{c.cr_weekday(day)}"
            except lib.Outside:
                wd = "fold"
            out.append(f"{c.cr_format_date(day)} {wd} {c.cr_format_time(bk.start - base)}-"
                       f"{c.cr_format_time(bk.stop - base)} {bk.who} #{bk.id}")
        out.append(f"total {len(rows)}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"cronicle": c._dump()}, "calls": {"cronicle": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"cronicle": fixture}}


def public():
    return [
        _case("hall 414.13.19 415.01.02\n"),
        _case("lab 414.13.20 414.14.02\npool 414.13.20 414.13.21\nkiln 413.14.02 414.01.01\n"),
        _case("hall 414.05.01 414.05.28\n"),
        _case("kiln 414.13.26 414.13.20\nkiln 414.13.20 414.13.20\nlab 414.5.01 414.05.02\n"),
        _case("lab 414.14.02 414.14.02\nhall 415.01.01 415.01.01\nkiln 414.13.27 415.13.27\n"),
    ]


def _query(rng, st, span):
    names = sorted(st.res)
    r = rng.random()
    res = rng.choice(names) if r < 0.85 else rng.choice(["pool", "Hall", "attic", "x" * 17])
    a = rng.choice(span)
    b = a + rng.choice([0, 1, 3, 7, 12, len(span), rng.randint(-5, 60)])
    ta, tb = _text(a), _text(max(b, 0))
    k = rng.random()
    if k < 0.06:
        ta = rng.choice([f"{_date(a)[0] + 1 - 1}.14.02", "0414.13.01", "414.13.29", "414.00.10", "414.1.01", "4.14.03"])
    elif k < 0.1:
        tb = rng.choice(["413.14.02", "180.14.02", "17.14.02", "x", "414.13.1"])
    return f"{res} {ta} {tb}"


def hidden(rng):
    cases = []
    for n in range(40):
        st, span = _random_store(rng, density=0.9 if n % 5 == 0 else 0.6)
        lines = [_query(rng, st, span) for _ in range(rng.randint(1, 8))]
        cases.append(_case("".join(x + "\n" for x in lines), st.text()))
    return cases
