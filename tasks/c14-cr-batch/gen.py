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
    st.res["hall"]["flaky"] = [2, 4, 5, 6, 9]
    st.res["kiln"]["flaky"] = [1, 3, 4, 5]
    st.res["lab"]["tries"] = 7
    st.res["lab"]["flaky"] = [9, 10, 12]
    return st.text()


FIXTURE = _default()


def _reason(lib, e):
    return {lib.Invalid: "invalid", lib.NotFound: "missing", lib.Blocked: "blocked",
            lib.Conflict: "taken", lib.Refused: "refused"}[type(e)]


def _write(lib, op, attempts):
    for k in range(attempts):
        try:
            return op()
        except lib.Refused:
            if k == attempts - 1:
                raise


def _step(lib, c, f, done):
    s = c.cr_stamp(c.cr_parse_date(f[2]), c.cr_parse_time(f[3]))
    if f[0] == "book":
        res, length, who = f[1], int(f[4]), f[5]
        bid = _write(lib, lambda: c.cr_book(res, s, s + length, who), 3)
        done.append((bid, None))
        return f"#{bid}"
    bid = int(f[1])
    old = c.cr_booking(bid).start
    _write(lib, lambda: c.cr_move(bid, s), 3)
    done.append((bid, old))
    return f"~{bid}"


def _batch(lib, c, n, steps):
    done, tokens = [], []
    for k, f in enumerate(steps, 1):
        try:
            tokens.append(_step(lib, c, f, done))
        except (lib.Invalid, lib.NotFound, lib.Blocked, lib.Conflict, lib.Refused) as e:
            for bid, old in reversed(done):
                if old is None:
                    c.cr_cancel(bid)
                else:
                    _write(lib, lambda: c.cr_move(bid, old), 1 << 30)
            return f"batch {n} failed at step {k}: {_reason(lib, e)}"
    return f"batch {n} ok: " + " ".join(tokens)


def _steps(stdin):
    """The batches of the input, each a list of its steps' words."""
    out, cur = [], None
    for line in stdin.splitlines():
        f = line.split()
        if f == ["batch"]:
            cur = []
        elif f == ["end"] and cur is not None:
            out.append(cur)
            cur = None
        elif cur is not None and ((f[:1] == ["book"] and len(f) == 6) or (f[:1] == ["move"] and len(f) == 4)):
            cur.append(f)
    return out


def solve(case):
    lib = oracle("cronicle", case["fixtures"]["cronicle"])
    c = lib.connect()
    out = [_batch(lib, c, n, steps) for n, steps in enumerate(_steps(case["stdin"]), 1)]
    return {"stdout": "".join(x + "\n" for x in out), "state": {"cronicle": c._dump()}, "calls": {"cronicle": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"cronicle": fixture}}


def _blocks(*batches):
    return "".join("batch\n" + "".join(s + "\n" for s in b) + "end\n" for b in batches)


def public():
    return [
        _case(_blocks(["book hall 414.13.20 05:00 50 eli", "book hall 414.13.20 13:00 50 eli", "move 1 414.13.20 15:00"],
                      ["move 1 414.13.20 15:00", "book kiln 414.13.20 09:00 30 fay"])),
        _case(_blocks(["move 2 414.13.21 06:00", "book hall 414.13.20 10:00 40 fay", "book hall 414.13.25 05:00 30 fay"],
                      ["book lab 414.13.20 19:00 10 eli"],
                      ["book lab 414.13.22 01:00 10 eli", "move 99 414.13.22 02:00"],
                      ["book lab 414.13.22 1:00 10 eli"],
                      ["book lab 414.13.22 01:00 10 eli", "move 7 414.13.22 02:00"])),
        _case(_blocks(["book kiln 414.13.20 09:00 30 gus", "move 13 414.13.20 10:00"],
                      ["move 10 414.13.21 05:00", "book kiln 414.13.20 05:00 30 gus"],
                      ["book kiln 414.13.20 04:00 10 gus"])),
        _case(_blocks(["move 6 414.13.21 10:00", "move 7 414.13.20 18:00", "move 6 414.13.21 12:00",
                       "book lab 414.13.21 10:00 50 hal", "move 8 414.13.21 00:00"],
                      ["move 6 414.13.22 18:00", "move 9 414.13.20 19:00", "book lab 414.14.02 19:00 50 hal",
                       "book lab 414.14.01 05:00 10 hal"],
                      ["book lab 414.14.02 19:00 50 hal"])),
        _case(_blocks(["book pool 414.13.20 05:00 50 eli"],
                      ["book hall 414.13.20 05:00 50 eli", "move 0 414.13.20 07:00"],
                      ["book hall 414.13.20 05:00 50 Hal"],
                      ["book hall 414.13.20 05:00 0 hal"],
                      ["move 3 414.13.21 20:00"],
                      ["book hall 414.13.20 05:00 50 eli", "book hall 414.13.20 06:00 50 eli",
                       "book hall 414.13.20 07:00 50 eli", "book hall 414.13.20 08:00 50 eli",
                       "move 4 414.13.20 09:00"])),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        st, span = _random_store(rng, density=0.3)
        for r in st.res.values():
            r["tries"] = rng.choice([0, 0, 0, 2, 9, 40])
            flaky = set()
            for _ in range(rng.randint(0, 8)):
                k = r["tries"] + rng.randint(1, 40)
                flaky.update(range(k, k + rng.choice([1, 1, 2, 3, 3, 4, 5])))
            r["flaky"] = sorted(flaky)
        names = sorted(st.res)
        known = {b[0]: (b[1], b[3] - b[2]) for b in st.bookings}
        ids = list(known) + list(range(st.next, st.next + 8)) + [0, 999]
        batches = []
        for _ in range(rng.randint(1, 6 if n < 34 else 20)):
            steps = []
            for _ in range(rng.randint(1, 6)):
                book = rng.random() < 0.6
                bid = rng.choice(ids)
                res = rng.choice(names) if rng.random() < 0.95 else rng.choice(["pool", "Lab"])
                ln = rng.choice([10, 30, 50, 100, 200])
                if not book and bid in known:
                    res, ln = known[bid]
                r = st.res.get(res, {"open": 0, "close": 1000, "rest": []})
                t = rng.randint(r["open"], max(r["open"], r["close"] - ln)) // 10 * 10
                time = f"{t // 50:02d}:{t % 50:02d}" if rng.random() < 0.97 else rng.choice(["20:00", "7:00", "19:60"])
                days = [d for d in span if res not in st.res or not st.closed(res, d)] or list(span)
                day = rng.choice(days if rng.random() < 0.9 else span)
                date = _text(day) if rng.random() < 0.97 else rng.choice(["x", "414.14.03", "1.1.01"])
                if book:
                    ln = ln if rng.random() < 0.97 else rng.choice([0, 1001])
                    who = rng.choice(_WHO) if rng.random() < 0.97 else "Zed"
                    steps.append(f"book {res} {date} {time} {ln} {who}")
                else:
                    steps.append(f"move {bid} {date} {time}")
            batches.append(steps)
        cases.append(_case(_blocks(*batches), st.text()))
    return cases
