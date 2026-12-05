"""cronicle: bookable resources on the Cronicle calendar. See cronicle.md."""
import re
from typing import NamedTuple

_FIXTURE = "cronicle_fixture.txt"
_STATE = "cronicle_state.txt"
_NAME = re.compile(r"[a-z0-9_]{1,16}")
_DATE = re.compile(r"([1-9][0-9]{0,3})\.([0-9]{2})\.([0-9]{2})")
_TIME = re.compile(r"([0-9]{2}):([0-9]{2})")
_COUNT = re.compile(r"0|[1-9][0-9]{0,3}")
_DAY = 1000
_MAX_YEAR = 9999
_PAGE = 20
_SEARCH_DAYS = 100


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Blocked(Error):
    kind = "blocked"


class Outside(Error):
    kind = "outside"


class Refused(Error):
    kind = "refused"


class Date(NamedTuple):
    year: int
    month: int
    day: int


class Booking(NamedTuple):
    id: int
    resource: str
    start: int
    stop: int
    who: str


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _long(y):
    return y % 6 == 0 and y % 90 != 0


def _mlen(y, m):
    return 28 if m <= 13 else 1 + _long(y)


def _before_year(y):
    n = y - 1
    return 365 * n + n // 6 - n // 90


_TOTAL_DAYS = _before_year(_MAX_YEAR + 1)
_MAX_STAMP = _TOTAL_DAYS * _DAY


def _ok_date(d):
    return (isinstance(d, tuple) and len(d) == 3 and all(_is_int(x) for x in d)
            and 1 <= d[0] <= _MAX_YEAR and 1 <= d[1] <= 14 and 1 <= d[2] <= _mlen(d[0], d[1]))


def _date(d):
    if not _ok_date(d):
        raise Invalid(f"bad date {d!r}")
    return Date(*d)


def _number(d):
    return _before_year(d[0]) + (d[1] - 1) * 28 + d[2] - 1


def _of_number(n):
    if not _is_int(n) or not 0 <= n < _TOTAL_DAYS:
        raise Invalid(f"day {n!r} is outside the calendar")
    y = n // 365 + 1
    while _before_year(y) > n:
        y -= 1
    r = n - _before_year(y)
    return Date(y, r // 28 + 1, r % 28 + 1)


def _weekday(d):
    return (364 * (d[0] - 1) + (d[1] - 1) * 28 + d[2] - 1) % 9


def _name(s, what="name"):
    if not isinstance(s, str) or not _NAME.fullmatch(s):
        raise Invalid(f"bad {what} {s!r}")


def _stamp(s):
    if not _is_int(s) or not 0 <= s < _MAX_STAMP:
        raise Invalid(f"bad stamp {s!r}")


def _span(start, stop):
    _stamp(start)
    if not _is_int(stop) or not start < stop <= _MAX_STAMP:
        raise Invalid(f"bad span {start!r} {stop!r}")


def _range(v, lo, hi, what):
    if not _is_int(v) or not lo <= v <= hi:
        raise Invalid(f"bad {what} {v!r}")


def _parse_date(text):
    m = _DATE.fullmatch(text) if isinstance(text, str) else None
    if not m:
        raise Invalid(f"bad date {text!r}")
    return _date(Date(int(m[1]), int(m[2]), int(m[3])))


def _fmt_date(d):
    return f"{d[0]}.{d[1]:02d}.{d[2]:02d}"


def _parse_time(text, allow_end):
    m = _TIME.fullmatch(text) if isinstance(text, str) else None
    if not m:
        raise Invalid(f"bad time {text!r}")
    h, mi = int(m[1]), int(m[2])
    if allow_end and h == 20 and mi == 0:
        return _DAY
    if h > 19 or mi > 49:
        raise Invalid(f"bad time {text!r}")
    return h * 50 + mi


def _fmt_time(m):
    return f"{m // 50:02d}:{m % 50:02d}"


def _holiday_key(key):
    f = key.split(".")
    if len(f) == 2:
        return (0, int(f[0]), int(f[1]))
    return (int(f[0]), int(f[1]), int(f[2]))


def _holiday_text(k):
    return f"{k[1]:02d}.{k[2]:02d}" if k[0] == 0 else _fmt_date(k)


def _parse(text):
    st = {"next": 1, "holidays": {}, "res": {}, "bookings": {}}
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        op, res = f[0], st["res"].get(f[1]) if len(f) > 1 else None
        if op == "next" and len(f) == 2:
            st["next"] = int(f[1])
        elif op == "holiday" and len(f) == 3:
            st["holidays"][_holiday_key(f[1])] = f[2]
        elif op == "resource" and len(f) >= 4:
            st["res"][f[1]] = {"open": int(f[2]), "close": int(f[3]), "rest": {int(w) for w in f[4:]},
                               "blackouts": [], "flaky": [], "tries": 0}
        elif op == "blackout" and res and len(f) == 4:
            res["blackouts"].append((int(f[2]), int(f[3])))
        elif op == "flaky" and res and len(f) == 3:
            res["flaky"].append(int(f[2]))
        elif op == "tries" and res and len(f) == 3:
            res["tries"] = int(f[2])
        elif op == "booking" and len(f) == 6:
            st["bookings"][int(f[1])] = Booking(int(f[1]), f[2], int(f[3]), int(f[4]), f[5])
    return st


class Client:
    def __init__(self, fixture, save):
        st = _parse(fixture)
        self._next = st["next"]
        self._holidays = st["holidays"]
        self._res = st["res"]
        self._bookings = st["bookings"]
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = [f"next {self._next}"]
        out += sorted(f"holiday {_holiday_text(k)} {v}" for k, v in self._holidays.items())
        for name in sorted(self._res):
            r = self._res[name]
            out.append(f"resource {name} {r['open']} {r['close']}" + "".join(f" {w}" for w in sorted(r["rest"])))
            out += [f"blackout {name} {a} {b}" for a, b in sorted(r["blackouts"])]
            out += [f"flaky {name} {n}" for n in sorted(r["flaky"])]
            if r["tries"]:
                out.append(f"tries {name} {r['tries']}")
            mine = sorted((b for b in self._bookings.values() if b.resource == name), key=lambda b: (b.start, b.id))
            out += [f"booking {b.id} {name} {b.start} {b.stop} {b.who}" for b in mine]
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    def _resource(self, name):
        if name not in self._res:
            raise NotFound(f"no resource {name}")
        return self._res[name]

    def _holiday_of(self, d):
        return self._holidays.get(tuple(d)) or self._holidays.get((0, d[1], d[2]))

    def _closed(self, r, d):
        return (d[1] <= 13 and _weekday(d) in r["rest"]) or self._holiday_of(d) is not None

    def _screen(self, name, start, stop, skip):
        """The blocked and conflict checks of a booking, ignoring booking skip."""
        r = self._res[name]
        day = start // _DAY
        if (stop - 1) // _DAY != day or start - day * _DAY < r["open"] or stop - day * _DAY > r["close"]:
            raise Blocked("outside opening hours")
        if self._closed(r, _of_number(day)):
            raise Blocked("closed that day")
        if any(a < stop and start < b for a, b in r["blackouts"]):
            raise Blocked("blacked out")
        for b in self._bookings.values():
            if b.id != skip and b.resource == name and b.start < stop and start < b.stop:
                raise Conflict(f"overlaps booking {b.id}")

    def _commit(self, name):
        r = self._res[name]
        r["tries"] += 1
        if r["tries"] in r["flaky"]:
            raise Refused("the store refused the write")

    def _windows(self, name, day):
        r = self._res[name]
        lo, hi = day * _DAY + r["open"], day * _DAY + r["close"]
        busy = [(b.start, b.stop) for b in self._bookings.values() if b.resource == name]
        busy += r["blackouts"]
        busy = sorted((max(a, lo), min(b, hi)) for a, b in busy if a < hi and lo < b)
        out, at = [], lo
        for a, b in busy:
            if a > at:
                out.append((at, a))
            at = max(at, b)
        if at < hi:
            out.append((at, hi))
        return out

    def @@cr_date(self, «year, month, day»):
        return self._run(lambda: _date((year, month, day)))

    def @@cr_parse_date(self, «text»):
        return self._run(lambda: _parse_date(text))

    def @@cr_format_date(self, «date»):
        return self._run(lambda: _fmt_date(_date(date)))

    def @@cr_day_number(self, «date»):
        return self._run(lambda: _number(_date(date)))

    def @@cr_date_of(self, «day»):
        return self._run(lambda: _of_number(day))

    def @@cr_weekday(self, «date»):
        def go():
            d = _date(date)
            if d.month == 14:
                raise Outside("fold days are outside the week")
            return _weekday(d)
        return self._run(go)

    def @@cr_add_days(self, «date, days»):
        def go():
            d = _date(date)
            if not _is_int(days):
                raise Invalid(f"bad days {days!r}")
            return _of_number(_number(d) + days)
        return self._run(go)

    def @@cr_add_months(self, «date, months»):
        def go():
            d = _date(date)
            if not _is_int(months) or d.month == 14:
                raise Invalid("cannot add months to a fold day")
            m = (d.year - 1) * 13 + d.month - 1 + months
            y = m // 13 + 1
            if not 1 <= y <= _MAX_YEAR:
                raise Invalid("result is outside the calendar")
            return Date(y, m % 13 + 1, d.day)
        return self._run(go)

    def @@cr_days_between(self, «first, last»):
        return self._run(lambda: _number(_date(last)) - _number(_date(first)))

    def @@cr_month_length(self, «year, month»):
        def go():
            _range(year, 1, _MAX_YEAR, "year")
            _range(month, 1, 14, "month")
            return _mlen(year, month)
        return self._run(go)

    def @@cr_year_length(self, «year»):
        def go():
            _range(year, 1, _MAX_YEAR, "year")
            return 365 + _long(year)
        return self._run(go)

    def @@cr_next_weekday(self, «date, weekday»):
        def go():
            n = _number(_date(date))
            _range(weekday, 0, 8, "weekday")
            while True:
                d = _of_number(n)
                if d.month <= 13 and _weekday(d) == weekday:
                    return d
                n += 1
        return self._run(go)

    def @@cr_parse_time(self, «text»):
        return self._run(lambda: _parse_time(text, True))

    def @@cr_format_time(self, «minute»):
        def go():
            _range(minute, 0, _DAY, "minute")
            return _fmt_time(minute)
        return self._run(go)

    def @@cr_stamp(self, «date, minute»):
        def go():
            d = _date(date)
            _range(minute, 0, _DAY - 1, "minute")
            return _number(d) * _DAY + minute
        return self._run(go)

    def @@cr_stamp_date(self, «stamp»):
        def go():
            _stamp(stamp)
            return _of_number(stamp // _DAY)
        return self._run(go)

    def @@cr_format_stamp(self, «stamp»):
        def go():
            _stamp(stamp)
            return _fmt_date(_of_number(stamp // _DAY)) + "@" + _fmt_time(stamp % _DAY)
        return self._run(go)

    def @@cr_parse_stamp(self, «text»):
        def go():
            parts = text.split("@") if isinstance(text, str) else []
            if len(parts) != 2:
                raise Invalid(f"bad stamp {text!r}")
            return _number(_parse_date(parts[0])) * _DAY + _parse_time(parts[1], False)
        return self._run(go)

    def @@cr_holiday(self, «date»):
        def go():
            name = self._holiday_of(_date(date))
            if name is None:
                raise NotFound("no holiday that day")
            return name
        return self._run(go)

    def @@cr_holidays(self, «year»):
        def go():
            _range(year, 1, _MAX_YEAR, "year")
            out = []
            for m in range(1, 15):
                for d in range(1, _mlen(year, m) + 1):
                    name = self._holiday_of((year, m, d))
                    if name is not None:
                        out.append((Date(year, m, d), name))
            return out
        return self._run(go)

    def @@cr_add_holiday(self, «date, name»):
        def go():
            d = _date(date)
            _name(name)
            if self._holiday_of(d) is not None:
                raise Conflict("already a holiday")
            self._holidays[tuple(d)] = name
        return self._run(go)

    def @@cr_add_resource(self, «name, opens, closes»):
        def go():
            _name(name)
            _range(opens, 0, _DAY - 1, "opening")
            _range(closes, opens + 1, _DAY, "closing")
            if name in self._res:
                raise Conflict(f"resource {name} exists")
            self._res[name] = {"open": opens, "close": closes, "rest": set(), "blackouts": [], "flaky": [], "tries": 0}
        return self._run(go)

    def @@cr_resources(self):
        return self._run(lambda: sorted(self._res))

    def @@cr_hours(self, «name»):
        def go():
            _name(name)
            r = self._resource(name)
            return (r["open"], r["close"])
        return self._run(go)

    def @@cr_set_hours(self, «name, opens, closes»):
        def go():
            _name(name)
            _range(opens, 0, _DAY - 1, "opening")
            _range(closes, opens + 1, _DAY, "closing")
            r = self._resource(name)
            for b in self._bookings.values():
                day = b.start // _DAY
                if b.resource == name and (b.start - day * _DAY < opens or b.stop - day * _DAY > closes):
                    raise Conflict(f"booking {b.id} falls outside the new hours")
            r["open"], r["close"] = opens, closes
        return self._run(go)

    def @@cr_rest_days(self, «name»):
        def go():
            _name(name)
            return sorted(self._resource(name)["rest"])
        return self._run(go)

    def @@cr_set_rest(self, «name, weekday, resting»):
        def go():
            _name(name)
            _range(weekday, 0, 8, "weekday")
            if not isinstance(resting, bool):
                raise Invalid(f"bad flag {resting!r}")
            r = self._resource(name)
            if resting:
                r["rest"].add(weekday)
            else:
                r["rest"].discard(weekday)
        return self._run(go)

    def @@cr_remove_resource(self, «name»):
        def go():
            _name(name)
            self._resource(name)
            if any(b.resource == name for b in self._bookings.values()):
                raise Conflict(f"resource {name} has bookings")
            del self._res[name]
        return self._run(go)

    def @@cr_add_blackout(self, «resource, since, till»):
        def go():
            _name(resource)
            _span(since, till)
            r = self._resource(resource)
            if any(a < till and since < b for a, b in r["blackouts"]):
                raise Conflict("overlaps a blackout")
            if any(b.resource == resource and b.start < till and since < b.stop for b in self._bookings.values()):
                raise Conflict("overlaps a booking")
            r["blackouts"].append((since, till))
        return self._run(go)

    def @@cr_blackouts(self, «resource»):
        def go():
            _name(resource)
            return sorted(self._resource(resource)["blackouts"])
        return self._run(go)

    def @@cr_lift_blackout(self, «resource, since»):
        def go():
            _name(resource)
            _stamp(since)
            r = self._resource(resource)
            hit = [x for x in r["blackouts"] if x[0] == since]
            if not hit:
                raise NotFound("no blackout starts there")
            r["blackouts"].remove(hit[0])
        return self._run(go)

    def @@cr_book(self, «resource, start, stop, who»):
        def go():
            _name(resource)
            _span(start, stop)
            _name(who, "who")
            self._resource(resource)
            self._screen(resource, start, stop, 0)
            self._commit(resource)
            bid = self._next
            self._next += 1
            self._bookings[bid] = Booking(bid, resource, start, stop, who)
            return bid
        return self._run(go)

    def @@cr_cancel(self, «id»):
        def go():
            _range(id, 1, 1 << 62, "id")
            if id not in self._bookings:
                raise NotFound(f"no booking {id}")
            del self._bookings[id]
        return self._run(go)

    def @@cr_booking(self, «id»):
        def go():
            _range(id, 1, 1 << 62, "id")
            if id not in self._bookings:
                raise NotFound(f"no booking {id}")
            return self._bookings[id]
        return self._run(go)

    def @@cr_bookings(self, «resource, since, till, limit»):
        def go():
            _name(resource)
            _range(since, 0, _MAX_STAMP, "since")
            _range(till, since, _MAX_STAMP, "till")
            _range(limit, 1, _PAGE, "limit")
            self._resource(resource)
            hit = sorted((b for b in self._bookings.values()
                          if b.resource == resource and since <= b.start < till), key=lambda b: (b.start, b.id))
            return hit[:limit]
        return self._run(go)

    def @@cr_check(self, «resource, start, stop»):
        def go():
            _name(resource)
            _span(start, stop)
            self._resource(resource)
            self._screen(resource, start, stop, 0)
        return self._run(go)

    def @@cr_free_windows(self, «resource, date»):
        def go():
            _name(resource)
            d = _date(date)
            r = self._resource(resource)
            if self._closed(r, d):
                raise Blocked("closed that day")
            return self._windows(resource, _number(d))
        return self._run(go)

    def @@cr_first_fit(self, «resource, since, length»):
        def go():
            _name(resource)
            _stamp(since)
            _range(length, 1, _DAY, "length")
            r = self._resource(resource)
            first = since // _DAY
            for day in range(first, min(first + _SEARCH_DAYS, _TOTAL_DAYS)):
                if self._closed(r, _of_number(day)):
                    continue
                for a, b in self._windows(resource, day):
                    s = max(a, since)
                    if b - s >= length:
                        return s
            raise NotFound("no room within the search horizon")
        return self._run(go)

    def @@cr_move(self, «id, start»):
        def go():
            _range(id, 1, 1 << 62, "id")
            _stamp(start)
            if id not in self._bookings:
                raise NotFound(f"no booking {id}")
            b = self._bookings[id]
            stop = start + b.stop - b.start
            self._screen(b.resource, start, stop, id)
            self._commit(b.resource)
            self._bookings[id] = b._replace(start=start, stop=stop)
        return self._run(go)

    def @@cr_occurrences(self, «rule, first, count»):
        def go():
            f = rule.split(" ") if isinstance(rule, str) else []
            d = _date(first)
            _range(count, 1, 100, "count")
            arg = int(f[1]) if len(f) == 2 and _COUNT.fullmatch(f[1]) else -1
            kind = f[0] if f else ""
            if not (f == ["fold"] or (kind == "every" and 1 <= arg <= 400) or (kind == "weekday" and 0 <= arg <= 8)
                    or (kind == "monthday" and 1 <= arg <= 28)):
                raise Invalid(f"bad rule {rule!r}")
            out, n = [], _first_on(kind, arg, _number(d))
            while len(out) < count and n < _TOTAL_DAYS:
                out.append(_of_number(n))
                n = n + arg if kind == "every" else _first_on(kind, arg, n + 1)
            return out
        return self._run(go)


def _first_on(kind, arg, n):
    """The first day on or after day n that the rule picks; _TOTAL_DAYS when none is left."""
    if n >= _TOTAL_DAYS:
        return _TOTAL_DAYS
    d = _of_number(n)
    if kind == "every":
        return n
    if kind == "fold":
        return n if d.month == 14 else _before_year(d.year) + 364
    if kind == "monthday":
        if d.month <= 13 and d.day <= arg:
            return n + arg - d.day
        if d.month <= 12:
            return _before_year(d.year) + d.month * 28 + arg - 1
        return min(_before_year(d.year + 1) + arg - 1, _TOTAL_DAYS)
    while n < _TOTAL_DAYS:
        d = _of_number(n)
        if d.month <= 13 and _weekday(d) == arg:
            return n
        n += 1
    return n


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
