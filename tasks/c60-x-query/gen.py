import random

from lr.libs import oracle

NAMES = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo", "kim", "lou", "mo", "ned", "ola", "pat",
         "quin", "rae", "sol", "tess", "uli", "vic", "wren", "xia", "yan", "zoe"]
EXERCISES = [("squat", "legs"), ("bench", "chest"), ("deadlift", "back"), ("row", "back"), ("press", "shoulders"),
             ("curl", "arms"), ("lunge", "legs"), ("dip", "chest"), ("pullup", "back"), ("snatch", "full"),
             ("clean", "full"), ("carry", "core"), ("step_up", "legs"), ("shrug", "back")]
TITLES = ["Legs", "Push", "Pull", "Full", "Easy", "Heavy", "Test", "Volume", "Deload", "Am.Session"]

TAPE = "lift"
SCAN = 100
PAGE = 50
SET_BATCH = 20
EX_BATCH = 50
LIMIT = 1 << 50


def _lines(xs):
    return "".join(x + "\n" for x in xs)


class World:
    """A random site, built by driving the oracle so that every record and
    count is one the library itself would produce."""

    def __init__(self, rng, names, exercises=6, workouts=(0, 6), days=(0, 60), sets=(1, 6), follow=0.3,
                 hidden=0.25, today=None):
        self.rng = rng
        self.today = today if today is not None else days[1] + rng.randint(0, 5)
        self.days = days
        self.lib = oracle("liftlog", "")
        self.c = c = self.lib.connect()
        self.handles = list(names)
        self.ids, self.tok, self.pw = {}, {}, {}
        for h in self.handles:
            self.pw[h] = f"{h}-pw{rng.randint(1, 99)}"
            self.ids[h] = c.ll_register(h, self.pw[h], h.capitalize())
            self.tok[h] = c.ll_login(h, self.pw[h])
        any_tok = self.tok[self.handles[0]]
        self.exercises = {}
        for name, group in rng.sample(EXERCISES, exercises):
            self.exercises[name] = c.ll_exercise_create(any_tok, name, group)
        for h in self.handles:
            for _ in range(rng.randint(*workouts)):
                self.workout(h, rng.randint(*days), rng.randint(*sets))
        for a in self.handles:
            for b in self.handles:
                if a != b and rng.random() < follow:
                    c.ll_follow(self.tok[a], self.ids[b])
        for h in self.handles:
            if rng.random() < hidden:
                c.ll_athlete_set_hidden(self.tok[h], True)

    def workout(self, h, day, nsets):
        c, rng = self.c, self.rng
        w = c.ll_workout_create(self.tok[h], day, rng.choice(TITLES))
        names = rng.sample(sorted(self.exercises), min(len(self.exercises), rng.randint(1, 3)))
        for _ in range(nsets):
            grams = rng.choice([rng.randint(4, 60) * 2500, rng.randint(1, 400) * 500, 0, 20000])
            c.ll_set_add(self.tok[h], w, self.exercises[rng.choice(names)], grams, rng.randint(1, 15))
        return w

    def workouts_of(self, h):
        return sorted(w.id for w in self.c._workouts.values() if w.athlete == self.ids[h])

    def sets_of(self, w):
        return sorted(s.id for s in self.c._sets.values() if s.workout == w)

    def change(self, h, rng, n):
        """n random edits to h's training after an index was built: new,
        moved, deleted and edited workouts, some invisible to the index."""
        c, tok = self.c, self.tok[h]
        for _ in range(n):
            ws = self.workouts_of(h)
            r = rng.random()
            if r < 0.3 or not ws:
                self.workout(h, rng.randint(*self.days), rng.randint(0, 5))
            elif r < 0.45:
                c.ll_workout_move(tok, rng.choice(ws), rng.randint(*self.days))
            elif r < 0.6:
                c.ll_workout_delete(tok, rng.choice(ws))
            elif r < 0.8:
                w = rng.choice(ws)
                if self.sets_of(w):
                    c.ll_set_update(tok, rng.choice(self.sets_of(w)), rng.randint(1, 80) * 2500, rng.randint(1, 15))
            elif r < 0.9:
                w = rng.choice(ws)
                c.ll_set_add(tok, w, rng.choice(sorted(self.exercises.values())), rng.randint(1, 80) * 2500,
                             rng.randint(1, 12))
            else:
                w = rng.choice(ws)
                if self.sets_of(w):
                    c.ll_set_delete(tok, rng.choice(self.sets_of(w)))

    def text(self, config=()):
        return _lines([f"today {self.today}", *config]) + self.c._dump()


class Session:
    """Calls through a token, riding out the rate limit and expiry."""

    def __init__(self, lib, c, handle, password):
        self.lib, self.c, self.handle, self.password = lib, c, handle, password
        self.tok = c.ll_login(handle, password)

    def __call__(self, fn, *args):
        lib = self.lib
        while True:
            try:
                return fn(self.tok, *args)
            except lib.RateLimited:
                n = self(self.c.ll_retry_after)
                if n > 0:
                    self(self.c.ll_wait, n)
            except lib.Expired:
                self.tok = self.c.ll_login(self.handle, self.password)


def _chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


class Index:
    """The tape `lift` and its copy in memory."""

    def __init__(self, kvlib, kv, lib, s=None):
        self.kvlib, self.kv, self.lib, self.s = kvlib, kv, lib, s
        self.keys = {}
        after = ""
        while True:
            try:
                page = kv.scan(TAPE, "", after, SCAN)
            except kvlib.NotFound:
                kv.create(TAPE)
                break
            self.keys.update(page)
            if len(page) < SCAN:
                break
            after = page[-1][0]

    def tracked(self):
        return {k[4:]: v for k, v in self.keys.items() if k.startswith("ath:")}

    def workout_keys(self, w):
        return [k for k in self.keys if k in (f"w:{w}", f"d:{w}", f"n:{w}") or k.startswith(f"l:{w}:")]

    def write(self, want):
        """Makes the tape hold `want`, writing only the differences."""
        n = 0
        for k in sorted(set(self.keys) | set(want)):
            if k in want and self.keys.get(k) != want[k]:
                self.kv.put(TAPE, k, want[k])
                n += 1
            elif k not in want:
                self.kv.remove(TAPE, k)
                n += 1
        self.keys = dict(want)
        return n

    def track(self, h):
        if h in self.tracked():
            return f"track {h}: already tracked"
        try:
            a = self.s(self.s.c.ll_athlete_find, h)
        except self.lib.Error as e:
            return f"track {h}: {e.kind}"
        self.write({**self.keys, f"ath:{h}": a.id})
        return f"track {h}: tracked as {a.id}"

    def untrack(self, h):
        tracked = self.tracked()
        if h not in tracked:
            return f"untrack {h}: not tracked"
        want = dict(self.keys)
        ws = [int(k[2:]) for k, v in self.keys.items() if k.startswith("w:") and v == tracked[h]]
        for w in ws:
            for k in self.workout_keys(w):
                del want[k]
        del want[f"ath:{h}"]
        self.write(want)
        return f"untrack {h}: removed {len(ws)} workouts"

    def refresh(self):
        c, s, out = self.s.c, self.s, []
        want = dict(self.keys)
        read = []
        for h, a in sorted(self.tracked().items()):
            listed, cursor = [], ""
            try:
                while True:
                    page, cursor = s(c.ll_workouts_list, a, 0, 100000, cursor, PAGE)
                    listed += page
                    if not cursor:
                        break
            except self.lib.Error as e:
                out.append(f"refresh {h}: {e.kind}")
                continue
            have = {int(k[2:]) for k, v in self.keys.items() if k.startswith("w:") and v == a}
            seen = {w.id for w in listed}
            counts = [0, 0, 0, 0]
            for w in sorted(have - seen):
                counts[2] += 1
                for k in self.workout_keys(w):
                    del want[k]
            for w in listed:
                if w.id in have and self.keys[f"d:{w.id}"] == w.day and self.keys[f"n:{w.id}"] == w.sets:
                    counts[3] += 1
                    continue
                counts[1 if w.id in have else 0] += 1
                for k in self.workout_keys(w.id):
                    del want[k]
                want.update({f"w:{w.id}": a, f"d:{w.id}": w.day, f"n:{w.id}": w.sets})
                if w.sets:
                    read.append(w.id)
            out.append(f"refresh {h}: {counts[0]} new, {counts[1]} changed, {counts[2]} gone, {counts[3]} kept")
        sets = []
        for batch in _chunks(sorted(read), SET_BATCH):
            sets += s(c.ll_sets_for_workouts, batch)
        known = {v for k, v in self.keys.items() if k.startswith("ex:")}
        for batch in _chunks(sorted({x.exercise for x in sets} - known), EX_BATCH):
            for e in s(c.ll_exercises_get_many, batch):
                want[f"ex:{e.name}"] = e.id
        agg = {}
        for x in sets:
            a = agg.setdefault((x.workout, x.exercise), [0, 0, 0, 0])
            a[0] += 1
            a[1] += x.reps
            a[2] += x.grams * x.reps
            a[3] = max(a[3], x.grams)
        for (w, e), a in agg.items():
            for suffix, v in zip("srvt", a, strict=True):
                want[f"l:{w}:{e}:{suffix}"] = v
        out.append(f"refresh: {self.write(want)} writes")
        return out

    def tables(self):
        k = self.keys
        handle = {v: h for h, v in self.tracked().items()}
        exname = {v: key[3:] for key, v in k.items() if key.startswith("ex:")}
        work = {}
        for key, v in k.items():
            if key.startswith("w:"):
                w = int(key[2:])
                work[w] = {"athlete": handle[v], "workout": w, "day": k[f"d:{w}"], "sets": k[f"n:{w}"],
                           "reps": 0, "volume": 0, "top": 0}
        lifts = {}
        for key, v in k.items():
            if key.startswith("l:"):
                _, w, e, f = key.split(":")
                w, e = int(w), int(e)
                row = lifts.setdefault((w, e), {"athlete": work[w]["athlete"], "workout": w, "day": work[w]["day"],
                                                "exercise": exname[e]})
                row[{"s": "sets", "r": "reps", "v": "volume", "t": "top"}[f]] = v
        for (w, _), row in lifts.items():
            work[w]["reps"] += row["reps"]
            work[w]["volume"] += row["volume"]
            work[w]["top"] = max(work[w]["top"], row["top"])
        return {"workouts": [work[w] for w in sorted(work)], "lifts": [lifts[x] for x in sorted(lifts)]}


# The query language.

KEYWORDS = {"select", "from", "where", "group", "by", "order", "asc", "desc", "limit", "and", "or", "not", "count",
            "sum", "min", "max", "avg", "workouts", "lifts"}
AGGREGATES = {"count", "sum", "min", "max", "avg"}
SYMBOLS2 = ("!=", "<=", ">=")
SYMBOLS1 = ",()*+-/%=<>"
DIGITS = "0123456789"
WORD = "abcdefghijklmnopqrstuvwxyz_"
NAMECH = WORD + DIGITS
ATTRS = {"workouts": {"athlete": "name", "workout": "int", "day": "int", "sets": "int", "reps": "int",
                      "volume": "int", "top": "int"},
         "lifts": {"athlete": "name", "workout": "int", "day": "int", "exercise": "name", "sets": "int",
                   "reps": "int", "volume": "int", "top": "int"}}
COMPARE = {"=", "!=", "<", "<=", ">", ">="}


class QueryError(Exception):
    def __init__(self, col, msg):
        super().__init__(f"error at {col}: {msg}")


class Overflow(Exception):
    pass


def tokenize(s):
    toks, i, n = [], 0, len(s)
    while i < n:
        ch = s[i]
        if ch == " ":
            i += 1
            continue
        if ch in DIGITS:
            j = i
            while j < n and s[j] in DIGITS:
                j += 1
            if j - i > 15:
                raise QueryError(i + 1, "bad token")
            toks.append(("int", s[i:j], i + 1))
        elif ch in WORD:
            j = i
            while j < n and s[j] in NAMECH:
                j += 1
            word = s[i:j]
            toks.append(("kw" if word in KEYWORDS else "ident", word, i + 1))
        elif ch == "'":
            j = i + 1
            while j < n and s[j] in NAMECH:
                j += 1
            if j >= n or s[j] != "'" or not 1 <= j - i - 1 <= 24:
                raise QueryError(i + 1, "bad token")
            j += 1
            toks.append(("name", s[i:j], i + 1))
        elif s[i:i + 2] in SYMBOLS2:
            j = i + 2
            toks.append(("sym", s[i:j], i + 1))
        elif ch in SYMBOLS1:
            j = i + 1
            toks.append(("sym", ch, i + 1))
        else:
            raise QueryError(i + 1, "bad token")
        i = j
    toks.append(("end", "end", n + 1))
    return toks


class Parser:
    """Recursive descent over an LL(1) grammar: the first token no rule can
    take is exactly the first one that ends every possible query."""

    def __init__(self, toks):
        self.toks, self.i = toks, 0

    def peek(self):
        return self.toks[self.i]

    def at(self, *texts):
        kind, text, _ = self.peek()
        return kind in ("kw", "sym") and text in texts

    def take(self):
        t = self.toks[self.i]
        self.i += 1
        return t

    def fail(self):
        _, text, col = self.peek()
        raise QueryError(col, f"unexpected {text}")

    def expect(self, text):
        if not self.at(text):
            self.fail()
        return self.take()

    def query(self):
        q = {"items": [], "where": None, "group": [], "order": [], "limit": None}
        self.expect("select")
        q["items"].append(self.expr())
        while self.at(","):
            self.take()
            q["items"].append(self.expr())
        self.expect("from")
        if not self.at("workouts", "lifts"):
            self.fail()
        q["table"] = self.take()[1]
        if self.at("where"):
            col = self.take()[2]
            q["where"] = (self.expr(), col)
        if self.at("group"):
            self.take()
            self.expect("by")
            q["group"].append(self.ident())
            while self.at(","):
                self.take()
                q["group"].append(self.ident())
        if self.at("order"):
            self.take()
            self.expect("by")
            q["order"].append(self.key())
            while self.at(","):
                self.take()
                q["order"].append(self.key())
        if self.at("limit"):
            self.take()
            if self.peek()[0] != "int":
                self.fail()
            q["limit"] = int(self.take()[1])
        if self.peek()[0] != "end":
            self.fail()
        return q

    def ident(self):
        if self.peek()[0] != "ident":
            self.fail()
        _, text, col = self.take()
        return (text, col)

    def key(self):
        e = self.expr()
        desc = False
        if self.at("asc", "desc"):
            desc = self.take()[1] == "desc"
        return (e, desc)

    def binary(self, sub, ops):
        left = sub()
        while self.at(*ops):
            _, op, col = self.take()
            left = ("bin", op, left, sub(), col)
        return left

    def expr(self):
        return self.binary(self.conj, ("or",))

    def conj(self):
        return self.binary(self.neg, ("and",))

    def neg(self):
        if self.at("not"):
            col = self.take()[2]
            return ("not", self.neg(), col)
        return self.cmp()

    def cmp(self):
        left = self.sum()
        if self.at(*COMPARE):
            _, op, col = self.take()
            left = ("bin", op, left, self.sum(), col)
        return left

    def sum(self):
        return self.binary(self.term, ("+", "-"))

    def term(self):
        return self.binary(self.unary, ("*", "/", "%"))

    def unary(self):
        if self.at("-"):
            col = self.take()[2]
            return ("neg", self.unary(), col)
        return self.atom()

    def atom(self):
        kind, text, col = self.peek()
        if kind == "int":
            self.take()
            return ("int", int(text), col)
        if kind == "name":
            self.take()
            return ("name", text[1:-1], col)
        if kind == "ident":
            self.take()
            return ("attr", text, col)
        if self.at("("):
            self.take()
            e = self.expr()
            self.expect(")")
            return e
        if self.at("count"):
            self.take()
            self.expect("(")
            self.expect("*")
            self.expect(")")
            return ("agg", "count", None, col)
        if self.at("sum", "min", "max", "avg"):
            self.take()
            self.expect("(")
            e = self.expr()
            self.expect(")")
            return ("agg", text, e, col)
        self.fail()


def has_aggregate(e):
    if e[0] == "agg":
        return True
    if e[0] == "bin":
        return has_aggregate(e[2]) or has_aggregate(e[3])
    if e[0] in ("neg", "not"):
        return has_aggregate(e[1])
    return False


def check(q):
    attrs = ATTRS[q["table"]]
    grouped = {g for g, _ in q["group"]}
    aggregated = bool(q["group"]) or any(has_aggregate(e) for e in q["items"])

    def walk(e, where, in_agg, aggs_ok):
        """The expression's type; where says where it stands."""
        kind = e[0]
        if kind == "int":
            return "int"
        if kind == "name":
            return "name"
        if kind == "attr":
            name, col = e[1], e[2]
            if name not in attrs:
                raise QueryError(col, f"unknown attribute {name}")
            if aggregated and where in ("select", "order") and not in_agg and name not in grouped:
                raise QueryError(col, f"ungrouped attribute {name}")
            return attrs[name]
        if kind == "agg":
            arg, col = e[2], e[3]
            t = walk(arg, where, True, aggs_ok) if arg is not None else "int"
            if not aggs_ok or in_agg:
                raise QueryError(col, "misplaced aggregate")
            if t != "int":
                raise QueryError(col, "type mismatch")
            return "int"
        if kind in ("neg", "not"):
            if walk(e[1], where, in_agg, aggs_ok) != "int":
                raise QueryError(e[2], "type mismatch")
            return "int"
        op, col = e[1], e[4]
        a = walk(e[2], where, in_agg, aggs_ok)
        b = walk(e[3], where, in_agg, aggs_ok)
        if op in COMPARE:
            if a != b:
                raise QueryError(col, "type mismatch")
        elif a != "int" or b != "int":
            raise QueryError(col, "type mismatch")
        return "int"

    for e in q["items"]:
        walk(e, "select", False, True)
    if q["where"]:
        if walk(q["where"][0], "where", False, False) != "int":
            raise QueryError(q["where"][1], "type mismatch")
    for name, col in q["group"]:
        if name not in attrs:
            raise QueryError(col, f"unknown attribute {name}")
    for e, _ in q["order"]:
        walk(e, "order", False, aggregated)
    return aggregated


def _fit(v):
    if abs(v) >= LIMIT:
        raise Overflow()
    return v


def _div(a, b):
    if b == 0:
        return 0
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def _mod(a, b):
    return 0 if b == 0 else a - _div(a, b) * b


def evaluate(e, row, group):
    """e's value for a row, or for a group of rows when group is not None."""
    kind = e[0]
    if kind in ("int", "name"):
        return e[1]
    if kind == "attr":
        return row[e[1]]
    if kind == "agg":
        fn, arg = e[1], e[2]
        if fn == "count":
            return len(group)
        vals = [evaluate(arg, r, None) for r in group]
        if not vals:
            return 0
        total = 0
        for v in vals:
            total = _fit(total + v)
        if fn == "sum":
            return total
        if fn == "min":
            return min(vals)
        if fn == "max":
            return max(vals)
        n = len(vals)
        q = _div(total, n)
        r = total - q * n
        if 2 * abs(r) >= n:
            q += 1 if total > 0 else -1
        return q
    if kind == "neg":
        return _fit(-evaluate(e[1], row, group))
    if kind == "not":
        return int(evaluate(e[1], row, group) == 0)
    op = e[1]
    a, b = evaluate(e[2], row, group), evaluate(e[3], row, group)
    if op == "and":
        return int(a != 0 and b != 0)
    if op == "or":
        return int(a != 0 or b != 0)
    if op in COMPARE:
        return int({"=": a == b, "!=": a != b, "<": a < b, "<=": a <= b, ">": a > b, ">=": a >= b}[op])
    if op == "+":
        return _fit(a + b)
    if op == "-":
        return _fit(a - b)
    if op == "*":
        return _fit(a * b)
    if op == "/":
        return _div(a, b)
    return _mod(a, b)


def _probe(q, rows, aggregated):
    """Raises Overflow if any way of computing the answer could leave 2^50:
    every expression on every row, and running sums of absolute values."""
    def walk(e):
        if e[0] == "agg" and e[2] is not None:
            total = 0
            for r in rows:
                total = _fit(total + abs(evaluate(e[2], r, None)))
            walk(e[2])
        elif e[0] == "bin":
            walk(e[2])
            walk(e[3])
        elif e[0] in ("neg", "not"):
            walk(e[1])

    exprs = list(q["items"]) + [e for e, _ in q["order"]]
    if q["where"]:
        for r in rows:
            evaluate(q["where"][0], r, None)
    for e in exprs:
        walk(e)
        if not aggregated:
            for r in rows:
                evaluate(e, r, None)


def run_query(line, tables, probe=False):
    try:
        q = Parser(tokenize(line)).query()
        aggregated = check(q)
    except QueryError as e:
        return [str(e)]
    rows = tables[q["table"]]
    if probe:
        _probe(q, rows, aggregated)
    kept = [r for r in rows if q["where"] is None or evaluate(q["where"][0], r, None) != 0]
    if not aggregated:
        units = [(r, None) for r in kept]
    elif not q["group"]:
        units = [(None, kept)]
    else:
        groups = {}
        for r in kept:
            groups.setdefault(tuple(r[g] for g, _ in q["group"]), []).append(r)
        units = [(groups[k][0], groups[k]) for k in sorted(groups)]
    result = []
    for row, group in units:
        vals = [evaluate(e, row, group) for e in q["items"]]
        keys = [evaluate(e, row, group) for e, _ in q["order"]]
        result.append((vals, keys))
    for i in reversed(range(len(q["order"]))):
        result.sort(key=lambda x, i=i: x[1][i], reverse=q["order"][i][1])
    if q["limit"] is not None:
        result = result[:q["limit"]]
    return [f"rows {len(result)}"] + [" ".join(str(v) for v in vals) for vals, _ in result]


def run(case, probe=False):
    """Runs a case; returns (stdout lines, liftlog client, kvtape client, bad)
    where bad lists the indexes of query lines that overflowed (probe only)."""
    lib = oracle("liftlog", case["fixtures"]["liftlog"])
    kvlib = oracle("kvtape", case["fixtures"]["kvtape"])
    c, kv = lib.connect(), kvlib.connect()
    lines = case["stdin"].splitlines()
    _, handle, password = lines[0].split()
    bad = []
    ix = Index(kvlib, kv, lib)
    try:
        ix.s = Session(lib, c, handle, password)
    except lib.Denied:
        return ["login denied"], c, kv, bad
    out, tables = [], None
    for n, line in enumerate(lines[1:], 1):
        f = line.split()
        if f[0] in ("track", "untrack", "refresh"):
            tables = None
            if f[0] == "track":
                out.append(ix.track(f[1]))
            elif f[0] == "untrack":
                out.append(ix.untrack(f[1]))
            else:
                out += ix.refresh()
            continue
        if tables is None:
            tables = ix.tables()
        try:
            out += run_query(line, tables, probe)
        except Overflow:
            if not probe:
                raise
            bad.append(n)
    return out, c, kv, bad


def solve(case):
    out, c, kv, _ = run(case)
    return {"stdout": _lines(out), "state": {"liftlog": c._dump(), "kvtape": kv._dump()},
            "calls": {"liftlog": c._calls, "kvtape": kv._calls}}


# Building cases.


class QueryGen:
    """Random queries over the grammar, mostly valid, some broken."""

    def __init__(self, rng, handles, exercises):
        self.rng, self.handles, self.exercises = rng, handles, exercises

    def lit(self, table, attr=None):
        rng = self.rng
        if attr == "exercise" or (attr is None and table == "lifts" and rng.random() < 0.5):
            pool = self.exercises + ["yoke"]
        else:
            pool = self.handles + ["zed"]
        return f"'{rng.choice(pool)}'"

    def intval(self, attr):
        rng = self.rng
        return str({"day": rng.randint(0, 60), "sets": rng.randint(0, 6), "reps": rng.randint(0, 60),
                    "volume": rng.randint(0, 400) * 1000, "top": rng.randint(0, 80) * 2500,
                    "workout": rng.randint(1, 200)}.get(attr, rng.randint(0, 20)))

    def num(self, table, depth):
        """An integer expression over row attributes."""
        rng = self.rng
        ints = [a for a, t in ATTRS[table].items() if t == "int"]
        r = rng.random()
        if depth <= 0 or r < 0.45:
            return rng.choice(ints) if rng.random() < 0.75 else str(rng.randint(0, 12))
        if r < 0.75:
            op = rng.choice(["+", "-", "*", "/", "%", "+", "-"])
            right = str(rng.randint(0, 9)) if op in "*/%" and rng.random() < 0.7 else self.num(table, depth - 1)
            sp = rng.choice(["", " "])
            return f"{self.num(table, depth - 1)}{sp}{op}{sp}{right}"
        if r < 0.85:
            return f"({self.num(table, depth - 1)})"
        return f"-{self.num(table, depth - 1)}"

    def cond(self, table, depth):
        rng = self.rng
        r = rng.random()
        names = [a for a, t in ATTRS[table].items() if t == "name"]
        if depth <= 0 or r < 0.5:
            if rng.random() < 0.3:
                a = rng.choice(names)
                return f"{a} {rng.choice(['=', '!=', '=', '<', '>='])} {self.lit(table, a)}"
            a = rng.choice([x for x, t in ATTRS[table].items() if t == "int"])
            left = a if rng.random() < 0.8 else self.num(table, 1)
            return f"{left} {rng.choice(sorted(COMPARE))} {self.intval(a)}"
        if r < 0.7:
            return f"{self.cond(table, depth - 1)} {rng.choice(['and', 'or'])} {self.cond(table, depth - 1)}"
        if r < 0.85:
            return f"not {self.cond(table, depth - 1)}"
        return f"({self.cond(table, depth - 1)})"

    def agg(self, table):
        rng = self.rng
        fn = rng.choice(["count", "sum", "min", "max", "avg", "sum", "max"])
        if fn == "count":
            return "count(*)"
        return f"{fn}({self.num(table, 1)})"

    def query(self):
        rng = self.rng
        table = rng.choice(["workouts", "lifts", "lifts"])
        names = [a for a, t in ATTRS[table].items() if t == "name"]
        attrs = list(ATTRS[table])
        parts = []
        if rng.random() < 0.55:
            group = rng.sample(names + ["day", "workout"], rng.randint(1, 2)) if rng.random() < 0.85 else []
            items = list(group) + [self.agg(table) for _ in range(rng.randint(1, 3))]
            if rng.random() < 0.2:
                items.append(f"{self.agg(table)} {rng.choice(['+', '-', '*', '/'])} {self.agg(table)}")
            rng.shuffle(items)
            keys_pool = list(group) + [self.agg(table)] + items
        else:
            group = []
            items = rng.sample(attrs, rng.randint(1, 3))
            if rng.random() < 0.5:
                items.append(self.num(table, 2))
            if rng.random() < 0.15:
                items.append(self.cond(table, 1))
            keys_pool = attrs + items
        parts.append("select " + ", ".join(items))
        parts.append(f"from {table}")
        if rng.random() < 0.6:
            parts.append("where " + self.cond(table, 2))
        if group:
            parts.append("group by " + ", ".join(group))
        if rng.random() < 0.7:
            keys = []
            for k in rng.sample(keys_pool, min(len(keys_pool), rng.randint(1, 3))):
                keys.append(k + rng.choice(["", "", " asc", " desc"]))
            parts.append("order by " + ", ".join(keys))
        if rng.random() < 0.4:
            parts.append(f"limit {rng.randint(0, 6)}")
        return " ".join(parts)

    def broken(self):
        rng = self.rng
        q = self.query()
        r = rng.random()
        words = q.split(" ")
        if r < 0.12:
            i = rng.randrange(len(words))
            return " ".join(words[:i] + words[i + 1:]) or "select"
        if r < 0.24:
            i = rng.randrange(len(words) + 1)
            junk = rng.choice(["(", ")", ",", "from", "by", "*", "3", "'ann'", "<", "group", "not", "desc", "count",
                               "limit", "=", "where", "select", "lifts", "x"])
            return " ".join(words[:i] + [junk] + words[i:])
        if r < 0.33:
            i = rng.randrange(len(q))
            return q[:i] + rng.choice(["!", "#", "A", "'", "''", "'Ann'", "1234567890123456", "!=", ".", "\""]) + q[i:]
        if r < 0.45:
            i = rng.randrange(len(words))
            words[i] = rng.choice(["dya", "weight", "exercise", "athlete", "name", "volume", "kg"])
            return " ".join(words)
        if r < 0.52:
            return q.replace("count(*)", rng.choice(["count(day)", "count()", "count(*", "sum(*)"]), 1) + \
                rng.choice(["", " )"])
        if r < 0.85:
            table = rng.choice(["workouts", "lifts"])
            a = rng.choice(["athlete", "exercise"])
            return rng.choice([
                f"select {a} + 1 from {table}",
                f"select sum({a}) from {table} group by day",
                f"select day from {table} where {a}",
                f"select max(top) from {table} where sum(reps) > 3",
                f"select day, count(*) from {table}",
                f"select athlete, sum(max(top)) from {table} group by athlete",
                f"select day from {table} order by count(*)",
                f"select athlete from {table} group by day",
                f"select -{a} from {table}",
                f"select day from {table} where {a} = 3",
                f"select not {a} from {table}",
                f"select count(*) from {table} group by weight",
                f"select day, count(*) from {table} group by day order by top",
                f"select day from {table} where {a} < 'ann' and 'x' or day",
                f"select {a}, avg({a}) from {table} group by {a}",
                f"select day < 3 < 5 from {table}",
                f"select day from {table} limit -1",
                f"select day from {table} limit 2 order by day",
                f"select day from {table} where",
                f"select (day from {table}",
            ])
        return rng.choice(["selec day from workouts", "select", "select day from", "select day form lifts",
                           "select day from sets", "count(*)", "select day, from lifts",
                           "select day from lifts where day > 3 group day", "select * from lifts",
                           "select day from lifts order day", "select day lifts", "SELECT day FROM lifts"])

    def line(self):
        return self.broken() if self.rng.random() < 0.35 else self.query()


def _build_index(w, viewer, handles, kv=None):
    """An index built by a run of viewer that tracked handles and refreshed."""
    kvlib = oracle("kvtape", "")
    kv = kv or kvlib.connect()
    s = Session(w.lib, w.c, viewer, w.pw[viewer])
    ix = Index(kvlib, kv, w.lib, s)
    for h in handles:
        ix.track(h)
    ix.refresh()
    return kv


def _fixture(kv, extra=()):
    for name, keys in extra:
        kv.create(name)
        for k, v in keys:
            kv.put(name, k, v)
    return kv._dump()


def _config(rng):
    out = []
    if rng.random() < 0.6:
        out.append(f"limit {rng.randint(2, 6)} {rng.randint(6, 12)}")
    if rng.random() < 0.5:
        out.append(f"ttl {rng.randint(3, 9)}")
    return out


def _finish(case):
    """Drops queries that could leave 2^50."""
    _, _, _, bad = run(case, probe=True)
    if bad:
        lines = case["stdin"].splitlines()
        case = {**case, "stdin": _lines(x for i, x in enumerate(lines) if i not in set(bad))}
    return case


def _case(stdin, liftlog, kvtape):
    return {"stdin": stdin, "fixtures": {"liftlog": liftlog, "kvtape": kvtape}}


def _default():
    rng = random.Random("c60-x-query")
    w = World(rng, ["ann", "bo", "cy", "dee", "eve"], exercises=6, workouts=(3, 5), days=(0, 40), sets=(1, 5),
              follow=0.0, hidden=0.0, today=45)
    c = w.c
    c.ll_follow(w.tok["bo"], w.ids["cy"])
    c.ll_follow(w.tok["cy"], w.ids["bo"])
    c.ll_athlete_set_hidden(w.tok["cy"], True)
    kv = _build_index(w, "ann", ["ann", "bo"])
    w.change("ann", random.Random("ann"), 3)
    w.change("bo", random.Random("bo"), 3)
    w.workout("dee", 41, 2)
    return w, kv


DEFAULT, DEFAULT_KV = _default()
LIFTLOG = DEFAULT.text(["limit 3 7", "ttl 5"])
KVTAPE = _fixture(DEFAULT_KV, [("notes", [("ann", 3), ("bo", 1)])])


def public():
    pw = DEFAULT.pw
    return [_case(_lines(x), LIFTLOG, KVTAPE) for x in [
        [f"login ann {pw['ann']}", "refresh",
         "select workout, day, sets, volume from workouts where athlete = 'ann' order by day, workout",
         "select athlete, count(*), sum(volume), max(top) from workouts group by athlete",
         "select exercise, avg(top), count(*) from lifts where day >= 10 group by exercise "
         "order by avg(top) desc limit 3"],
        [f"login bo {pw['bo']}", "track dee", "track cy", "track bo", "track zed", "track Eve", "refresh",
         "select athlete, exercise, max(top), sum(reps) from lifts group by athlete, exercise "
         "order by athlete, max(top) desc",
         "select day / 10, count(*), sum(sets) from workouts where not athlete = 'bo' group by day "
         "order by day / 10 desc limit 5"],
        [f"login bo {pw['bo']}",
         "select day from workouts where (day > 3",
         "select dya from workouts",
         "select day, sum(volume) from workouts",
         "select athlete + 1 from lifts",
         "select max(top) from lifts where sum(reps) > 3",
         "select day from lifts where top >= 50000 and day = 'cy'",
         "select workout, -day % 7, top / 1000 from workouts order by top desc limit 2",
         "untrack ann",
         "select count(*), sum(sets), avg(volume) from workouts",
         "untrack ann"],
        [f"login dee {pw['ann']}", "refresh"],
        [f"login eve {pw['eve']}", "track eve", "track cy", "track ann", "refresh", "untrack bo", "refresh",
         "select athlete, count(*) from lifts group by athlete",
         "select exercise, sum(volume) / sum(reps), min(top) from lifts group by exercise order by exercise",
         "select select from lifts", "select day from lifts where day > 1234567890123456",
         "select day, count(*) from lifts group by day having count(*) > 1",
         "select 'eve', 3 * (2 + day) from workouts where athlete = 'eve' and (day < 10 or day > 30)",
         "select count(*) from workouts where athlete = 'cy'"],
    ]]


def _hidden_case(rng, n):
    big = n % 10 == 9
    count = rng.randint(6, 8) if big else rng.randint(3, 7)
    names = sorted(rng.sample(NAMES, count))
    w = World(rng, names, exercises=rng.randint(3, 10), workouts=(15, 30) if big else (0, 8), days=(0, 60),
              sets=(0, 5) if rng.random() < 0.3 else (1, 5))
    me = rng.choice(names)
    kv = None
    if big or rng.random() < 0.7:
        viewer = rng.choice(names) if rng.random() < 0.3 else me
        kv = _build_index(w, viewer, rng.sample(names, rng.randint(max(1, count - 3), count)))
        if rng.random() < 0.4:
            kv = _build_index(w, viewer, rng.sample(names, rng.randint(0, 2)), kv)
        for h in names:
            if rng.random() < 0.6:
                w.change(h, rng, rng.randint(1, 3 if big else 4))
    kvtext = ""
    if kv is not None:
        kvtext = _fixture(kv, [("notes", [("a", 1)])] if rng.random() < 0.3 else [])
    else:
        kvtext = rng.choice(["", "tape other\nput x 1\n", "tape lift\n", "tape lift\ntape notes\nput b 2\n"])
    lines = [f"login {me} {w.pw[me] + ('x' if rng.random() < 0.04 else '')}"]
    qg = QueryGen(rng, names, sorted(w.exercises))
    cmds = []
    if kv is None:
        cmds += [f"track {h}" for h in rng.sample(names, rng.randint(1, count))]
    for _ in range(rng.randint(0, 3)):
        x = rng.random()
        if x < 0.6:
            cmds.append(f"track {rng.choice(names + ['zed', 'Ann', 'x' * 25, 'ann_'])}")
        elif x < 0.8:
            cmds.append(f"untrack {rng.choice(names + ['zed'])}")
        else:
            cmds.append("refresh")
    if rng.random() < 0.3:
        rng.shuffle(cmds)
    if rng.random() < 0.9:
        cmds.append("refresh")
    lines += cmds
    for _ in range(rng.randint(6, 18)):
        lines.append(qg.line())
        if rng.random() < 0.05:
            lines.append(rng.choice(["refresh", f"untrack {rng.choice(names)}", f"track {rng.choice(names)}"]))
    return _finish(_case(_lines(lines), w.text(_config(rng)), kvtext))


def _settled_case(rng):
    """A large index that is mostly up to date, refreshed more than once: a run
    that reads the sets of every listed workout, not only of the new and
    changed ones, pays for it."""
    count = rng.randint(5, 8)
    names = sorted(rng.sample(NAMES, count))
    w = World(rng, names, exercises=rng.randint(4, 10), workouts=(30, 50), days=(0, 200), sets=(1, 5))
    me = rng.choice(names)
    kv = _build_index(w, me, names if rng.random() < 0.7 else names[1:])
    for h in rng.sample(names, rng.randint(1, 3)):
        w.change(h, rng, rng.randint(1, 3))
    lines = [f"login {me} {w.pw[me]}", "refresh"]
    qg = QueryGen(rng, names, sorted(w.exercises))
    for _ in range(rng.randint(6, 14)):
        lines.append(qg.line())
        if rng.random() < 0.25:
            lines.append(rng.choice(["refresh", "refresh", f"track {rng.choice(names + ['zed'])}"]))
    lines.append("refresh")
    return _finish(_case(_lines(lines), w.text(_config(rng)), _fixture(kv)))


def hidden(rng):
    return [_settled_case(rng) if n % 4 else _hidden_case(rng, n) for n in range(60)]
