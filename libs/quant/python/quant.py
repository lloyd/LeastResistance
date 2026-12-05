"""quant: exact integer quantities, a unit registry, registers and series. See quant.md."""
import re

_FIXTURE = "quant_fixture.txt"
_STATE = "quant_state.txt"
_UNIT = re.compile(r"[A-Za-z][A-Za-z0-9_]{0,7}")
_DIM = re.compile(r"[a-z]{1,12}")
_NAME = re.compile(r"[a-z][a-z0-9_]{0,15}")
_TEXT = re.compile(r"(-?)(0|[1-9][0-9]{0,9}) ([A-Za-z][A-Za-z0-9_]{0,7})")
_LIMIT = 10**9
_FACTOR_MAX = 10000
_MAX_DIMENSIONS = 64
_MAX_UNITS = 256
_MAX_READINGS = 10000
_DEFAULT_CAPACITY = 100
_MODES = ("floor", "ceil", "nearest", "exact")

_BUILTIN_DIMENSIONS = {"length": "m", "mass": "g", "time": "s", "liquid": "ml"}
_BUILTIN_UNITS = {
    "m": ("length", 1, 1), "km": ("length", 1000, 1), "cm": ("length", 1, 100),
    "mm": ("length", 1, 1000), "in": ("length", 127, 5000), "ft": ("length", 381, 1250),
    "yd": ("length", 1143, 1250),
    "g": ("mass", 1, 1), "kg": ("mass", 1000, 1), "mg": ("mass", 1, 1000),
    "s": ("time", 1, 1), "ms": ("time", 1, 1000), "min": ("time", 60, 1), "h": ("time", 3600, 1),
    "ml": ("liquid", 1, 1), "cl": ("liquid", 10, 1), "l": ("liquid", 1000, 1),
}


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Denied(Error):
    kind = "denied"


class Mismatch(Error):
    kind = "mismatch"


class Inexact(Error):
    kind = "inexact"


class Overflow(Error):
    kind = "overflow"


class Insufficient(Error):
    kind = "insufficient"


class Full(Error):
    kind = "full"


class Busy(Error):
    kind = "busy"


class Quantity:
    """An integer amount of a unit. Compare quantities of different units with the client."""
    __slots__ = ("amount", "unit")

    def __init__(self, amount, unit):
        self.amount = amount
        self.unit = unit

    def __eq__(self, other):
        return isinstance(other, Quantity) and (self.amount, self.unit) == (other.amount, other.unit)

    def __hash__(self):
        return hash((self.amount, self.unit))

    def __repr__(self):
        return f"Quantity({self.amount!r}, {self.unit!r})"


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _gcd(a, b):
    while b:
        a, b = b, a % b
    return a


def _div_round(n, d, mode):
    """n / d rounded by mode, for d > 0."""
    q, r = divmod(n, d)
    if r == 0:
        return q
    if mode == "exact":
        raise Inexact(f"{n}/{d} is not whole")
    if mode == "ceil":
        return q + 1
    if mode == "nearest" and (2 * r > d or (2 * r == d and q % 2 != 0)):
        return q + 1
    return q


def _parse(text):
    st = {"capacity": _DEFAULT_CAPACITY, "dims": dict(_BUILTIN_DIMENSIONS), "units": dict(_BUILTIN_UNITS),
          "regs": {}, "sealed": set(), "jams": {}, "series": {}}
    cur = None
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "capacity" and len(f) >= 2:
            st["capacity"] = int(f[1])
        elif f[0] == "dimension" and len(f) >= 3:
            st["dims"][f[1]] = f[2]
            st["units"][f[2]] = (f[1], 1, 1)
        elif f[0] == "unit" and len(f) >= 5:
            st["units"][f[1]] = (f[2], int(f[3]), int(f[4]))
        elif f[0] == "register" and len(f) >= 4:
            st["regs"][f[1]] = Quantity(int(f[2]), f[3])
            if len(f) >= 5 and f[4] == "sealed":
                st["sealed"].add(f[1])
        elif f[0] == "jam" and len(f) >= 3:
            st["jams"][f[1]] = int(f[2])
        elif f[0] == "series" and len(f) >= 2:
            cur = st["series"].setdefault(f[1], [])
        elif f[0] == "reading" and len(f) >= 3 and cur is not None:
            cur.append(Quantity(int(f[1]), f[2]))
    return st


class Client:
    def __init__(self, fixture, save):
        st = _parse(fixture)
        self._capacity = st["capacity"]
        self._dims = st["dims"]
        self._units = st["units"]
        self._regs = st["regs"]
        self._sealed = st["sealed"]
        self._jams = st["jams"]
        self._series = st["series"]
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = [f"capacity {self._capacity}"]
        for d in sorted(self._dims):
            if d not in _BUILTIN_DIMENSIONS:
                out.append(f"dimension {d} {self._dims[d]}")
        bases = set(self._dims.values())
        for u in sorted(self._units):
            if u not in _BUILTIN_UNITS and u not in bases:
                d, n, m = self._units[u]
                out.append(f"unit {u} {d} {n} {m}")
        for r in sorted(self._regs):
            q = self._regs[r]
            out.append(f"register {r} {q.amount} {q.unit}" + (" sealed" if r in self._sealed else ""))
        for r in sorted(self._jams):
            if self._jams[r] > 0:
                out.append(f"jam {r} {self._jams[r]}")
        for s in sorted(self._series):
            out.append(f"series {s}")
            out.extend(f"reading {q.amount} {q.unit}" for q in self._series[s])
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    @staticmethod
    def _check(pattern, s, what):
        if not isinstance(s, str) or not pattern.fullmatch(s):
            raise Invalid(f"bad {what} {s!r}")

    @staticmethod
    def _check_qty(q):
        amount, unit = getattr(q, "amount", None), getattr(q, "unit", None)
        if not isinstance(unit, str) or not _UNIT.fullmatch(unit):
            raise Invalid(f"bad unit {unit!r}")
        if not _is_int(amount) or not -_LIMIT <= amount <= _LIMIT:
            raise Invalid(f"bad amount {amount!r}")

    @staticmethod
    def _check_mode(mode):
        if mode not in _MODES:
            raise Invalid(f"bad mode {mode!r}")

    def _unit(self, unit):
        if unit not in self._units:
            raise NotFound(f"no unit {unit}")
        return self._units[unit]

    def _reg(self, name):
        if name not in self._regs:
            raise NotFound(f"no register {name}")
        return self._regs[name]

    def _writable(self, name):
        if name in self._sealed:
            raise Denied(f"register {name} is sealed")
        if self._jams.get(name, 0) > 0:
            self._jams[name] -= 1
            raise Busy(f"register {name} is busy")

    def _into(self, q, unit, mode):
        """q's amount in unit, rounded by mode; mismatch, inexact, then overflow."""
        fd, fn, fm = self._units[q.unit]
        td, tn, tm = self._units[unit]
        if fd != td:
            raise Mismatch(f"{q.unit} is {fd}, {unit} is {td}")
        return _div_round(q.amount * fn * tm, fm * tn, mode)

    @staticmethod
    def _bound(v):
        if not -_LIMIT <= v <= _LIMIT:
            raise Overflow(f"{v} is out of range")
        return v

    def @@qu_dimensions(self):
        return self._run(lambda: sorted(self._dims))

    def @@qu_units(self, «dimension»):
        def go():
            self._check(_DIM, dimension, "dimension")
            if dimension not in self._dims:
                raise NotFound(f"no dimension {dimension}")
            return sorted(u for u, v in self._units.items() if v[0] == dimension)
        return self._run(go)

    def @@qu_dimension_of(self, «unit»):
        def go():
            self._check(_UNIT, unit, "unit")
            return self._unit(unit)[0]
        return self._run(go)

    def @@qu_factor(self, «unit»):
        def go():
            self._check(_UNIT, unit, "unit")
            _, n, m = self._unit(unit)
            return (n, m)
        return self._run(go)

    def @@qu_base_unit(self, «dimension»):
        def go():
            self._check(_DIM, dimension, "dimension")
            if dimension not in self._dims:
                raise NotFound(f"no dimension {dimension}")
            return self._dims[dimension]
        return self._run(go)

    def @@qu_define_unit(self, «name, base, num, den»):
        def go():
            self._check(_UNIT, name, "unit")
            self._check(_UNIT, base, "unit")
            for v in (num, den):
                if not _is_int(v) or not 1 <= v <= _FACTOR_MAX:
                    raise Invalid(f"bad factor part {v!r}")
            d, bn, bm = self._unit(base)
            if name in self._units:
                raise Conflict(f"unit {name} exists")
            n, m = bn * num, bm * den
            g = _gcd(n, m)
            n, m = n // g, m // g
            if n > _FACTOR_MAX or m > _FACTOR_MAX:
                raise Overflow(f"factor {n}/{m} is too large")
            if len(self._units) >= _MAX_UNITS:
                raise Full("too many units")
            self._units[name] = (d, n, m)
        return self._run(go)

    def @@qu_define_dimension(self, «dimension, unit»):
        def go():
            self._check(_DIM, dimension, "dimension")
            self._check(_UNIT, unit, "unit")
            if dimension in self._dims:
                raise Conflict(f"dimension {dimension} exists")
            if unit in self._units:
                raise Conflict(f"unit {unit} exists")
            if len(self._dims) >= _MAX_DIMENSIONS or len(self._units) >= _MAX_UNITS:
                raise Full("too many dimensions or units")
            self._dims[dimension] = unit
            self._units[unit] = (dimension, 1, 1)
        return self._run(go)

    def @@qu_remove_unit(self, «name»):
        def go():
            self._check(_UNIT, name, "unit")
            d = self._unit(name)[0]
            if name in _BUILTIN_UNITS or self._dims[d] == name:
                raise Denied(f"unit {name} cannot be removed")
            used = any(q.unit == name for q in self._regs.values())
            used = used or any(q.unit == name for s in self._series.values() for q in s)
            if used:
                raise Conflict(f"unit {name} is in use")
            del self._units[name]
        return self._run(go)

    def @@qu_make(self, «amount, unit»):
        def go():
            q = Quantity(amount, unit)
            self._check_qty(q)
            self._unit(unit)
            return q
        return self._run(go)

    def @@qu_parse(self, «text»):
        def go():
            m = _TEXT.fullmatch(text) if isinstance(text, str) else None
            if not m:
                raise Invalid(f"bad quantity text {text!r}")
            amount = int(m.group(2))
            if amount > _LIMIT:
                raise Invalid(f"amount out of range in {text!r}")
            self._unit(m.group(3))
            return Quantity(-amount if m.group(1) else amount, m.group(3))
        return self._run(go)

    def @@qu_format(self, «q»):
        def go():
            self._check_qty(q)
            self._unit(q.unit)
            return f"{q.amount} {q.unit}"
        return self._run(go)

    def @@qu_convert(self, «q, unit, mode»):
        def go():
            self._check_qty(q)
            self._check(_UNIT, unit, "unit")
            self._check_mode(mode)
            self._unit(q.unit)
            self._unit(unit)
            return Quantity(self._bound(self._into(q, unit, mode)), unit)
        return self._run(go)

    def _combine(self, a, b, sign):
        self._check_qty(a)
        self._check_qty(b)
        self._unit(a.unit)
        self._unit(b.unit)
        v = self._into(b, a.unit, "exact")
        return Quantity(self._bound(a.amount + sign * v), a.unit)

    def @@qu_add(self, «a, b»):
        return self._run(lambda: self._combine(a, b, 1))

    def @@qu_sub(self, «a, b»):
        return self._run(lambda: self._combine(a, b, -1))

    def @@qu_scale(self, «q, num, den, mode»):
        def go():
            self._check_qty(q)
            if not _is_int(num) or not -_FACTOR_MAX <= num <= _FACTOR_MAX:
                raise Invalid(f"bad numerator {num!r}")
            if not _is_int(den) or not 1 <= den <= _FACTOR_MAX:
                raise Invalid(f"bad denominator {den!r}")
            self._check_mode(mode)
            self._unit(q.unit)
            return Quantity(self._bound(_div_round(q.amount * num, den, mode)), q.unit)
        return self._run(go)

    def @@qu_compare(self, «a, b»):
        def go():
            self._check_qty(a)
            self._check_qty(b)
            ad, an, am = self._unit(a.unit)
            bd, bn, bm = self._unit(b.unit)
            if ad != bd:
                raise Mismatch(f"{a.unit} is {ad}, {b.unit} is {bd}")
            x, y = a.amount * an * bm, b.amount * bn * am
            return (x > y) - (x < y)
        return self._run(go)

    def @@qu_store(self, «name, q»):
        def go():
            self._check(_NAME, name, "register name")
            self._check_qty(q)
            self._unit(q.unit)
            self._writable(name)
            if name not in self._regs and len(self._regs) >= self._capacity:
                raise Full("no free register")
            self._regs[name] = Quantity(q.amount, q.unit)
        return self._run(go)

    def @@qu_load(self, «name»):
        def go():
            self._check(_NAME, name, "register name")
            q = self._reg(name)
            return Quantity(q.amount, q.unit)
        return self._run(go)

    def @@qu_clear(self, «name»):
        def go():
            self._check(_NAME, name, "register name")
            self._reg(name)
            self._writable(name)
            del self._regs[name]
        return self._run(go)

    def @@qu_exists(self, «name»):
        def go():
            self._check(_NAME, name, "register name")
            return name in self._regs
        return self._run(go)

    def @@qu_registers(self, «prefix, after, limit»):
        def go():
            if not isinstance(prefix, str) or not isinstance(after, str):
                raise Invalid("prefix and after must be text")
            if not _is_int(limit) or not 1 <= limit <= 100:
                raise Invalid(f"bad limit {limit!r}")
            names = sorted(r for r in self._regs if r.startswith(prefix) and r.encode() > after.encode())
            return names[:limit]
        return self._run(go)

    def _move(self, name, q, sign):
        self._check(_NAME, name, "register name")
        self._check_qty(q)
        cur = self._reg(name)
        self._unit(q.unit)
        self._writable(name)
        v = cur.amount + sign * self._into(q, cur.unit, "exact")
        if sign < 0 and v < 0:
            raise Insufficient(f"register {name} holds {cur.amount} {cur.unit}")
        self._regs[name] = Quantity(self._bound(v), cur.unit)
        return Quantity(v, cur.unit)

    def @@qu_deposit(self, «name, q»):
        return self._run(lambda: self._move(name, q, 1))

    def @@qu_withdraw(self, «name, q»):
        return self._run(lambda: self._move(name, q, -1))

    def @@qu_rebase(self, «name, unit, mode»):
        def go():
            self._check(_NAME, name, "register name")
            self._check(_UNIT, unit, "unit")
            self._check_mode(mode)
            cur = self._reg(name)
            self._unit(unit)
            self._writable(name)
            q = Quantity(self._bound(self._into(cur, unit, mode)), unit)
            self._regs[name] = q
            return Quantity(q.amount, q.unit)
        return self._run(go)

    def @@qu_seal(self, «name»):
        def go():
            self._check(_NAME, name, "register name")
            self._reg(name)
            if name in self._sealed:
                raise Conflict(f"register {name} is sealed")
            self._sealed.add(name)
        return self._run(go)

    def @@qu_unseal(self, «name»):
        def go():
            self._check(_NAME, name, "register name")
            self._reg(name)
            if name not in self._sealed:
                raise Conflict(f"register {name} is not sealed")
            self._sealed.discard(name)
        return self._run(go)

    def @@qu_record(self, «series, q»):
        def go():
            self._check(_NAME, series, "series name")
            self._check_qty(q)
            d = self._unit(q.unit)[0]
            log = self._series.get(series, [])
            if log and self._units[log[0].unit][0] != d:
                raise Mismatch(f"series {series} is not {d}")
            if len(log) >= _MAX_READINGS:
                raise Full(f"series {series} is full")
            log.append(Quantity(q.amount, q.unit))
            self._series[series] = log
            return len(log) - 1
        return self._run(go)

    def @@qu_readings(self, «series, start, limit»):
        def go():
            self._check(_NAME, series, "series name")
            if not _is_int(limit) or not 1 <= limit <= 100:
                raise Invalid(f"bad limit {limit!r}")
            if not _is_int(start):
                raise Invalid(f"bad start {start!r}")
            if series not in self._series:
                raise NotFound(f"no series {series}")
            log = self._series[series]
            if not 0 <= start <= len(log):
                raise Invalid(f"bad start {start!r}")
            return [Quantity(q.amount, q.unit) for q in log[start:start + limit]]
        return self._run(go)

    def @@qu_series_length(self, «series»):
        def go():
            self._check(_NAME, series, "series name")
            if series not in self._series:
                raise NotFound(f"no series {series}")
            return len(self._series[series])
        return self._run(go)

    def @@qu_truncate(self, «series, length»):
        def go():
            self._check(_NAME, series, "series name")
            if not _is_int(length):
                raise Invalid(f"bad length {length!r}")
            if series not in self._series:
                raise NotFound(f"no series {series}")
            log = self._series[series]
            if not 0 <= length <= len(log):
                raise Invalid(f"bad length {length!r}")
            del log[length:]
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
