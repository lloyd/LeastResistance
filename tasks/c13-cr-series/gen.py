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


def _series(lib, c, f):
    res, first, count, time, length, who, rule = f[1], f[2], int(f[3]), f[4], int(f[5]), f[6], " ".join(f[7:])
    try:
        day = c.cr_parse_date(first)
        minute = c.cr_parse_time(time)
        dates = c.cr_occurrences(rule, day, count)
    except lib.Invalid:
        return ["invalid"]
    out, booked = [], 0
    for d in dates:
        try:
            s = c.cr_stamp(d, minute)
            bid = c.cr_book(res, s, s + length, who)
            out.append(f"{c.cr_format_date(d)} #{bid}")
            booked += 1
        except lib.Blocked:
            out.append(f"{c.cr_format_date(d)} closed")
        except lib.Conflict:
            out.append(f"{c.cr_format_date(d)} taken")
        except lib.Invalid:
            return ["invalid"]
        except lib.NotFound:
            return ["missing"]
    return out + [f"booked {booked} of {len(dates)}"]


def _clear(lib, c, f):
    res, who = f[1], f[2]
    try:
        since = c.cr_stamp(c.cr_parse_date(f[3]), 0)
        till = c.cr_stamp(c.cr_parse_date(f[4]), 999) + 1
        n, at = 0, since
        while True:
            page = c.cr_bookings(res, at, till, 20)
            for bk in page:
                if bk.who == who:
                    c.cr_cancel(bk.id)
                    n += 1
            if len(page) < 20:
                break
            at = page[-1].start + 1
    except lib.Invalid:
        return ["invalid"]
    except lib.NotFound:
        return ["missing"]
    return [f"cleared {n}"]


def solve(case):
    lib = oracle("cronicle", case["fixtures"]["cronicle"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        f = line.split()
        if len(f) >= 8 and f[0] == "series":
            out += _series(lib, c, f)
        elif len(f) == 5 and f[0] == "clear":
            out += _clear(lib, c, f)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"cronicle": c._dump()}, "calls": {"cronicle": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"cronicle": fixture}}


def public():
    return [
        _case("series hall 414.13.18 6 06:00 60 eli weekday 1\nseries hall 414.13.18 3 06:30 60 fay weekday 1\n"),
        _case("series lab 414.13.20 4 19:00 50 eli fold\nseries kiln 414.13.19 5 05:00 30 gus monthday 20\n"
              "series kiln 414.13.19 2 05:00 30 gus monthday 29\n"),
        _case("clear hall ed 414.05.01 414.05.28\nclear hall ed 414.05.01 414.05.28\nclear hall ana 414.13.01 415.13.01\n"
              "clear pool ana 414.13.01 415.01.01\nclear hall ana 415.01.01 414.13.01\n"),
        _case("series lab 414.13.20 5 00:00 100 hal every 2\nseries lab 414.13.20 2 20:00 10 hal every 1\n"
              "series pool 414.13.20 2 01:00 10 hal every 1\nseries lab 414.13.20 2 01:00 10 Hal every 1\n"
              "series lab 414.13.20 2 01:00 10 hal every 0\nclear lab hal 414.13.22 414.13.30\n"),
        _case("series hall 414.05.01 30 06:00 40 ed every 1\nclear hall ed 414.04.28 414.06.02\n"
              "series hall 414.05.10 3 06:00 40 ed every 9\n"),
    ]


_RULES = ["every 1", "every 2", "every 3", "every 7", "every 9", "every 13", "every 28", "every 400",
          "weekday 0", "weekday 4", "weekday 8", "monthday 1", "monthday 14", "monthday 28", "fold",
          "every 0", "weekday 9", "monthday 29", "every 03", "fortnight"]


def hidden(rng):
    cases = []
    for n in range(40):
        st, span = _random_store(rng, density=0.4)
        names = sorted(st.res)
        lines = []
        for _ in range(rng.randint(2, 12 if n < 34 else 60)):
            done = [x for x in lines if x.startswith("series")]
            if done and rng.random() < 0.2:
                f = rng.choice(done).split()
                f[6] = rng.choice(_WHO)
                f[3] = str(rng.randint(1, 30))
                lines.append(" ".join(f))
            elif rng.random() < 0.65:
                res = rng.choice(names) if rng.random() < 0.92 else rng.choice(["pool", "Lab"])
                first = _text(rng.choice(span) - rng.randint(0, 40))
                if rng.random() < 0.04:
                    first = rng.choice(["414.14.03", "1.1.01", "x"])
                t = rng.choice([rng.randint(0, 999), 250, 300, 500, 630])
                time = f"{t // 50:02d}:{t % 50:02d}" if rng.random() < 0.95 else rng.choice(["20:00", "19:50", "7:00"])
                length = rng.choice([10, 30, 60, 100, 200, 1000, 0])
                who = rng.choice(_WHO) if rng.random() < 0.96 else "Zed"
                rule = rng.choice(_RULES)
                count = rng.choice([1, 2, 5, 10, 20, 50, 100, 0, 101])
                lines.append(f"series {res} {first} {count} {time} {length} {who} {rule}")
            else:
                res = rng.choice(names) if rng.random() < 0.92 else "pool"
                a = rng.choice(span) - rng.randint(0, 10)
                b = a + rng.choice([0, 1, 5, 20, 60, 200, -3])
                lines.append(f"clear {res} {rng.choice(_WHO)} {_text(a)} {_text(max(b, 0))}")
        cases.append(_case("".join(x + "\n" for x in lines), st.text()))
    return cases
