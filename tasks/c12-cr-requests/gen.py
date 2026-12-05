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


def _start(c, date, time):
    """The stamp a request names, or None when its date or time is not valid."""
    try:
        return c.cr_stamp(c.cr_parse_date(date), c.cr_parse_time(time))
    except Exception as e:
        if getattr(e, "kind", "") == "invalid":
            return None
        raise


def _request(lib, c, f):
    op = f[0]
    if op in ("book", "bump"):
        res, date, time, length, who = f[1], f[2], f[3], int(f[4]), f[5]
        s = _start(c, date, time)
        if s is None:
            return "invalid"
        try:
            return f"#{c.cr_book(res, s, s + length, who)}"
        except lib.Conflict:
            if op == "book":
                raise
        try:
            found = c.cr_first_fit(res, s, length)
        except lib.NotFound:
            return "taken"
        if found // 1000 != s // 1000:
            return "taken"
        bid = c.cr_book(res, found, found + length, who)
        return f"#{bid} at {c.cr_format_time(found % 1000)}"
    if op == "cancel":
        c.cr_cancel(int(f[1]))
        return f"cancelled #{f[1]}"
    if op == "move":
        s = _start(c, f[2], f[3])
        if s is None:
            return "invalid"
        c.cr_move(int(f[1]), s)
        return f"moved #{f[1]}"
    if op == "shift":
        bk = c.cr_booking(int(f[1]))
        day = c.cr_add_days(c.cr_stamp_date(bk.start), int(f[2]))
        c.cr_move(bk.id, c.cr_stamp(day, bk.start % 1000))
        return f"moved #{bk.id} to {c.cr_format_date(day)}"
    if op == "show":
        bk = c.cr_booking(int(f[1]))
        base = bk.start - bk.start % 1000
        date = c.cr_format_date(c.cr_stamp_date(bk.start))
        span = f"{c.cr_format_time(bk.start - base)}-{c.cr_format_time(bk.stop - base)}"
        return f"#{bk.id} {bk.resource} {date} {span} {bk.who}"
    return None


def solve(case):
    lib = oracle("cronicle", case["fixtures"]["cronicle"])
    c = lib.connect()
    out = []
    reasons = {"invalid": "invalid", "not_found": "missing", "blocked": "blocked", "conflict": "taken"}
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        try:
            r = _request(lib, c, f)
        except lib.Error as e:
            r = reasons[e.kind]
        if r is not None:
            out.append(r)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"cronicle": c._dump()}, "calls": {"cronicle": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"cronicle": fixture}}


def public():
    return [
        _case("book hall 414.13.20 05:00 50 eli\nbook hall 414.13.20 11:00 30 eli\nbump hall 414.13.20 11:00 30 eli\n"
              "book hall 414.13.25 05:00 30 eli\nbook lab 414.14.01 05:00 30 eli\nbook lab 414.14.02 19:30 25 eli\n"
              "show 37\nshow 38\n"),
        _case("show 2\nmove 2 414.13.21 06:00\nshift 2 1\nshift 4 -1\ncancel 4\ncancel 4\nshow 4\nshift 6 2\nshow 6\n"),
        _case("book hall 414.13.20 20:00 10 eli\nbook hall 414.13.20 5:00 10 eli\nbook hall 413.14.02 05:00 10 eli\n"
              "book pool 414.13.20 05:00 10 eli\nbook hall 414.13.20 05:00 10 Eli\nbook hall 414.13.20 17:40 20 eli\n"
              "bump kiln 414.13.20 05:00 100 eli\nbump kiln 414.13.20 05:00 400 eli\nmove 99 414.13.20 05:00\n"),
        _case("bump lab 414.13.20 18:00 50 fay\nbump lab 414.13.20 17:30 60 fay\nshift 7 -1\nmove 7 414.13.20 15:00\n"
              "show 7\nbook lab 414.13.21 00:00 1000 gus\nshift 12 -6\nshift 12 1\n"),
        _case("cancel 1\nbook hall 414.13.20 03:00 70 hal\nshow 37\nmove 37 414.13.20 02:00\nmove 37 414.13.20 02:30\n"
              "shift 37 9\nshift 37 -999999\nbook hall 414.05.13 06:00 40 hal\nbump hall 414.05.13 06:00 40 hal\n"),
    ]


def _when(rng, span):
    n = rng.choice(span)
    date = _text(n)
    t = rng.randint(0, 999)
    time = f"{t // 50:02d}:{t % 50:02d}"
    k = rng.random()
    if k < 0.04:
        date = rng.choice([f"{_date(n)[0]}.14.03", f"{_date(n)[0]}.1.01", "0.01.01", "x"])
    elif k < 0.08:
        time = rng.choice(["20:00", "19:50", "7:30", "24:00", "07:5"])
    return date, time


def hidden(rng):
    cases = []
    for n in range(40):
        st, span = _random_store(rng, density=0.5)
        names = sorted(st.res)
        hi = st.next + 8
        lines = []
        for _ in range(rng.randint(5, 60 if n < 34 else 150)):
            op = rng.choices(["book", "bump", "cancel", "move", "shift", "show"], [30, 15, 10, 15, 15, 15])[0]
            if op in ("book", "bump"):
                res = rng.choice(names) if rng.random() < 0.9 else rng.choice(["pool", "Lab"])
                date, time = _when(rng, span)
                length = rng.choice([10, 30, 50, 100, 150, 300, rng.randint(1, 400), 60, 0, 1000])
                who = rng.choice(_WHO) if rng.random() < 0.95 else rng.choice(["Ann", "x" * 17])
                lines.append(f"{op} {res} {date} {time} {length} {who}")
                hi += 1
            elif op == "move":
                date, time = _when(rng, span)
                lines.append(f"move {rng.randint(1, hi)} {date} {time}")
            elif op == "shift":
                days = rng.choice([1, -1, 2, 9, -9, 3, rng.randint(-30, 30), 0, 10 ** 7])
                lines.append(f"shift {rng.randint(1, hi)} {days}")
            else:
                lines.append(f"{op} {rng.randint(1, hi)}")
        cases.append(_case("".join(x + "\n" for x in lines), st.text()))
    return cases
