import sys

import kvtape
import liftlog

TAPE = "lift"
SCAN = 100
PAGE = 50
SET_BATCH = 20
EX_BATCH = 50
LAST_DAY = 100000

KEYWORDS = {"select", "from", "where", "group", "by", "order", "asc", "desc", "limit", "and", "or", "not", "count",
            "sum", "min", "max", "avg", "workouts", "lifts"}
COMPARE = {"=", "!=", "<", "<=", ">", ">="}
DIGITS = "0123456789"
WORD_START = "abcdefghijklmnopqrstuvwxyz_"
WORD_CHARS = WORD_START + DIGITS
ATTRS = {
    "workouts": {"athlete": "name", "workout": "int", "day": "int", "sets": "int", "reps": "int", "volume": "int",
                 "top": "int"},
    "lifts": {"athlete": "name", "workout": "int", "day": "int", "exercise": "name", "sets": "int", "reps": "int",
              "volume": "int", "top": "int"},
}


class Session:
    """Calls liftlog with a token, riding out the rate limit and expiry."""

    def __init__(self, client, handle, password):
        self.client, self.handle, self.password = client, handle, password
        self.token = client.@@ll_login(«handle, password»)

    def __call__(self, fn):
        while True:
            try:
                return fn(self.client, self.token)
            except liftlog.RateLimited:
                ticks = self(lambda c, t: c.@@ll_retry_after(«t»))
                if ticks > 0:
                    self(lambda c, t, n=ticks: c.@@ll_wait(«t, n»))
            except liftlog.Expired:
                self.token = self.client.@@ll_login(«self.handle, self.password»)


def chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


class Index:
    """The tape and a copy of its live keys."""

    def __init__(self, store):
        self.store, self.session = store, None
        self.keys = {}
        after = ""
        while True:
            try:
                page = store.@@scan(«TAPE, "", after, SCAN»)
            except kvtape.NotFound:
                store.@@create(«TAPE»)
                return
            self.keys.update(page)
            if len(page) < SCAN:
                return
            after = page[-1][0]

    def tracked(self):
        return {k[4:]: v for k, v in self.keys.items() if k.startswith("ath:")}

    def workouts_of(self, athlete):
        return [int(k[2:]) for k, v in self.keys.items() if k.startswith("w:") and v == athlete]

    def forget_workout(self, want, w):
        prefix = f"l:{w}:"
        for k in [f"w:{w}", f"d:{w}", f"n:{w}"] + [k for k in self.keys if k.startswith(prefix)]:
            want.pop(k, None)

    def write(self, want):
        """Makes the tape hold want, writing only what differs, in key order."""
        writes = 0
        for k in sorted(self.keys.keys() | want.keys()):
            if k not in want:
                self.store.@@remove(«TAPE, k»)
                writes += 1
            elif self.keys.get(k) != want[k]:
                self.store.@@put(«TAPE, k, want[k]»)
                writes += 1
        self.keys = want
        return writes

    def track(self, handle):
        if f"ath:{handle}" in self.keys:
            return [f"track {handle}: already tracked"]
        try:
            athlete = self.session(lambda c, t: c.@@ll_athlete_find(«t, handle»))
        except liftlog.Error as e:
            return [f"track {handle}: {e.kind}"]
        self.write({**self.keys, f"ath:{handle}": athlete.id})
        return [f"track {handle}: tracked as {athlete.id}"]

    def untrack(self, handle):
        if f"ath:{handle}" not in self.keys:
            return [f"untrack {handle}: not tracked"]
        want = dict(self.keys)
        gone = self.workouts_of(self.keys[f"ath:{handle}"])
        for w in gone:
            self.forget_workout(want, w)
        del want[f"ath:{handle}"]
        self.write(want)
        return [f"untrack {handle}: removed {len(gone)} workouts"]

    def list_workouts(self, athlete):
        items, cursor = [], ""
        while True:
            got, cursor = self.session(
                lambda c, t, at=cursor: c.@@ll_workouts_list(«t, athlete, 0, LAST_DAY, at, PAGE»))
            items += got
            if not cursor:
                return items

    def refresh(self):
        s, out, want, read = self.session, [], dict(self.keys), []
        for handle, athlete in sorted(self.tracked().items()):
            try:
                listed = self.list_workouts(athlete)
            except liftlog.Error as e:
                out.append(f"refresh {handle}: {e.kind}")
                continue
            indexed = set(self.workouts_of(athlete))
            seen = {w.id for w in listed}
            new = changed = kept = 0
            for w in indexed - seen:
                self.forget_workout(want, w)
            for w in listed:
                if w.id in indexed:
                    if self.keys[f"d:{w.id}"] == w.day and self.keys[f"n:{w.id}"] == w.sets:
                        kept += 1
                        continue
                    changed += 1
                else:
                    new += 1
                self.forget_workout(want, w.id)
                want.update({f"w:{w.id}": athlete, f"d:{w.id}": w.day, f"n:{w.id}": w.sets})
                if w.sets:
                    read.append(w.id)
            gone = len(indexed - seen)
            out.append(f"refresh {handle}: {new} new, {changed} changed, {gone} gone, {kept} kept")
        sets = []
        for batch in chunks(sorted(read), SET_BATCH):
            sets += s(lambda c, t, ids=batch: c.@@ll_sets_for_workouts(«t, ids»))
        known = {v for k, v in self.keys.items() if k.startswith("ex:")}
        for batch in chunks(sorted({x.exercise for x in sets} - known), EX_BATCH):
            for e in s(lambda c, t, ids=batch: c.@@ll_exercises_get_many(«t, ids»)):
                want[f"ex:{e.name}"] = e.id
        for x in sets:
            base = f"l:{x.workout}:{x.exercise}:"
            want[base + "s"] = want.get(base + "s", 0) + 1
            want[base + "r"] = want.get(base + "r", 0) + x.reps
            want[base + "v"] = want.get(base + "v", 0) + x.grams * x.reps
            want[base + "t"] = max(want.get(base + "t", 0), x.grams)
        out.append(f"refresh: {self.write(want)} writes")
        return out

    def tables(self):
        keys = self.keys
        handles = {v: k[4:] for k, v in keys.items() if k.startswith("ath:")}
        names = {v: k[3:] for k, v in keys.items() if k.startswith("ex:")}
        workouts = {}
        for k, v in keys.items():
            if k.startswith("w:"):
                w = int(k[2:])
                workouts[w] = {"athlete": handles[v], "workout": w, "day": keys[f"d:{w}"], "sets": keys[f"n:{w}"],
                               "reps": 0, "volume": 0, "top": 0}
        lifts = {}
        field = {"s": "sets", "r": "reps", "v": "volume", "t": "top"}
        for k, v in keys.items():
            if k.startswith("l:"):
                _, w, e, f = k.split(":")
                w, e = int(w), int(e)
                owner = workouts[w]
                row = lifts.setdefault((w, e), {"athlete": owner["athlete"], "workout": w, "day": owner["day"],
                                                "exercise": names[e]})
                row[field[f]] = v
        for (w, _), row in lifts.items():
            workouts[w]["reps"] += row["reps"]
            workouts[w]["volume"] += row["volume"]
            workouts[w]["top"] = max(workouts[w]["top"], row["top"])
        return {"workouts": [workouts[w] for w in sorted(workouts)], "lifts": [lifts[k] for k in sorted(lifts)]}


class QueryError(Exception):
    def __init__(self, col, problem):
        super().__init__(f"error at {col}: {problem}")


def tokenize(line):
    """Tokens as (kind, text, column), ending with an end token."""
    toks, i, n = [], 0, len(line)
    while i < n:
        ch = line[i]
        if ch == " ":
            i += 1
            continue
        j = i + 1
        if ch in DIGITS:
            while j < n and line[j] in DIGITS:
                j += 1
            if j - i > 15:
                raise QueryError(i + 1, "bad token")
            kind = "int"
        elif ch in WORD_START:
            while j < n and line[j] in WORD_CHARS:
                j += 1
            kind = "kw" if line[i:j] in KEYWORDS else "ident"
        elif ch == "'":
            while j < n and line[j] in WORD_CHARS:
                j += 1
            if j >= n or line[j] != "'" or not 2 <= j - i <= 25:
                raise QueryError(i + 1, "bad token")
            j += 1
            kind = "name"
        elif line[i:i + 2] in ("!=", "<=", ">="):
            j, kind = i + 2, "sym"
        elif ch in ",()*+-/%=<>":
            kind = "sym"
        else:
            raise QueryError(i + 1, "bad token")
        toks.append((kind, line[i:j], i + 1))
        i = j
    toks.append(("end", "end", n + 1))
    return toks


class Parser:
    """Recursive descent. The grammar needs one token of lookahead, so the
    first token no rule accepts is the first one no query can continue with."""

    def __init__(self, toks):
        self.toks, self.pos = toks, 0

    def current(self):
        return self.toks[self.pos]

    def at(self, *texts):
        kind, text, _ = self.current()
        return kind in ("kw", "sym") and text in texts

    def next(self):
        tok = self.toks[self.pos]
        self.pos += 1
        return tok

    def fail(self):
        _, text, col = self.current()
        raise QueryError(col, f"unexpected {text}")

    def expect(self, text):
        if not self.at(text):
            self.fail()
        return self.next()

    def comma_list(self, item):
        items = [item()]
        while self.at(","):
            self.next()
            items.append(item())
        return items

    def query(self):
        self.expect("select")
        q = {"items": self.comma_list(self.expr), "where": None, "group": [], "order": [], "limit": None}
        self.expect("from")
        if not self.at("workouts", "lifts"):
            self.fail()
        q["table"] = self.next()[1]
        if self.at("where"):
            col = self.next()[2]
            q["where"] = (self.expr(), col)
        if self.at("group"):
            self.next()
            self.expect("by")
            q["group"] = self.comma_list(self.ident)
        if self.at("order"):
            self.next()
            self.expect("by")
            q["order"] = self.comma_list(self.key)
        if self.at("limit"):
            self.next()
            if self.current()[0] != "int":
                self.fail()
            q["limit"] = int(self.next()[1])
        if self.current()[0] != "end":
            self.fail()
        return q

    def ident(self):
        if self.current()[0] != "ident":
            self.fail()
        _, text, col = self.next()
        return text, col

    def key(self):
        e = self.expr()
        desc = False
        if self.at("asc", "desc"):
            desc = self.next()[1] == "desc"
        return e, desc

    def chain(self, operand, ops):
        left = operand()
        while self.at(*ops):
            _, op, col = self.next()
            left = ("bin", op, left, operand(), col)
        return left

    def expr(self):
        return self.chain(self.conj, ("or",))

    def conj(self):
        return self.chain(self.neg, ("and",))

    def neg(self):
        if self.at("not"):
            col = self.next()[2]
            return ("not", self.neg(), col)
        left = self.chain(self.term, ("+", "-"))
        if self.at(*COMPARE):
            _, op, col = self.next()
            left = ("bin", op, left, self.chain(self.term, ("+", "-")), col)
        return left

    def term(self):
        return self.chain(self.unary, ("*", "/", "%"))

    def unary(self):
        if self.at("-"):
            col = self.next()[2]
            return ("minus", self.unary(), col)
        kind, text, col = self.current()
        if kind == "int":
            self.next()
            return ("int", int(text), col)
        if kind == "name":
            self.next()
            return ("name", text[1:-1], col)
        if kind == "ident":
            self.next()
            return ("attr", text, col)
        if self.at("("):
            self.next()
            e = self.expr()
            self.expect(")")
            return e
        if self.at("count"):
            self.next()
            self.expect("(")
            self.expect("*")
            self.expect(")")
            return ("agg", "count", None, col)
        if self.at("sum", "min", "max", "avg"):
            self.next()
            self.expect("(")
            arg = self.expr()
            self.expect(")")
            return ("agg", text, arg, col)
        self.fail()


def children(e):
    if e[0] == "bin":
        return [e[2], e[3]]
    if e[0] in ("minus", "not"):
        return [e[1]]
    if e[0] == "agg" and e[2] is not None:
        return [e[2]]
    return []


def has_aggregate(e):
    return e[0] == "agg" or any(has_aggregate(c) for c in children(e))


def check(q):
    """Raises the first problem; returns whether the query is aggregated."""
    attrs = ATTRS[q["table"]]
    grouped = {name for name, _ in q["group"]}
    aggregated = bool(q["group"]) or any(has_aggregate(e) for e in q["items"])

    def typed(e, clause, inside):
        kind = e[0]
        if kind in ("int", "name"):
            return kind
        if kind == "attr":
            _, name, col = e
            if name not in attrs:
                raise QueryError(col, f"unknown attribute {name}")
            if aggregated and clause != "where" and not inside and name not in grouped:
                raise QueryError(col, f"ungrouped attribute {name}")
            return attrs[name]
        if kind == "agg":
            _, _, arg, col = e
            t = typed(arg, clause, True) if arg is not None else "int"
            if inside or clause == "where" or (clause == "order" and not aggregated):
                raise QueryError(col, "misplaced aggregate")
            if t != "int":
                raise QueryError(col, "type mismatch")
            return "int"
        if kind in ("minus", "not"):
            if typed(e[1], clause, inside) != "int":
                raise QueryError(e[2], "type mismatch")
            return "int"
        _, op, left, right, col = e
        a, b = typed(left, clause, inside), typed(right, clause, inside)
        if (a != b) if op in COMPARE else (a != "int" or b != "int"):
            raise QueryError(col, "type mismatch")
        return "int"

    for e in q["items"]:
        typed(e, "select", False)
    if q["where"] and typed(q["where"][0], "where", False) != "int":
        raise QueryError(q["where"][1], "type mismatch")
    for name, col in q["group"]:
        if name not in attrs:
            raise QueryError(col, f"unknown attribute {name}")
    for e, _ in q["order"]:
        typed(e, "order", False)
    return aggregated


def divide(a, b):
    if b == 0:
        return 0
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def evaluate(e, row, group):
    kind = e[0]
    if kind in ("int", "name"):
        return e[1]
    if kind == "attr":
        return row[e[1]]
    if kind == "agg":
        fn, arg = e[1], e[2]
        if fn == "count":
            return len(group)
        values = [evaluate(arg, r, None) for r in group]
        if not values:
            return 0
        if fn == "min":
            return min(values)
        if fn == "max":
            return max(values)
        total = sum(values)
        if fn == "sum":
            return total
        n = len(values)
        q = divide(total, n)
        if 2 * abs(total - q * n) >= n:
            q += 1 if total > 0 else -1
        return q
    if kind == "minus":
        return -evaluate(e[1], row, group)
    if kind == "not":
        return int(evaluate(e[1], row, group) == 0)
    op = e[1]
    a, b = evaluate(e[2], row, group), evaluate(e[3], row, group)
    if op == "and":
        return int(a != 0 and b != 0)
    if op == "or":
        return int(a != 0 or b != 0)
    if op == "=":
        return int(a == b)
    if op == "!=":
        return int(a != b)
    if op == "<":
        return int(a < b)
    if op == "<=":
        return int(a <= b)
    if op == ">":
        return int(a > b)
    if op == ">=":
        return int(a >= b)
    if op == "+":
        return a + b
    if op == "-":
        return a - b
    if op == "*":
        return a * b
    if op == "/":
        return divide(a, b)
    return 0 if b == 0 else a - divide(a, b) * b


def answer(line, tables):
    try:
        q = Parser(tokenize(line)).query()
        aggregated = check(q)
    except QueryError as e:
        return [str(e)]
    rows = [r for r in tables[q["table"]] if q["where"] is None or evaluate(q["where"][0], r, None) != 0]
    if not aggregated:
        units = [(r, None) for r in rows]
    elif not q["group"]:
        units = [(None, rows)]
    else:
        groups = {}
        for r in rows:
            groups.setdefault(tuple(r[name] for name, _ in q["group"]), []).append(r)
        units = [(groups[k][0], groups[k]) for k in sorted(groups)]
    result = [([evaluate(e, row, group) for e in q["items"]], [evaluate(e, row, group) for e, _ in q["order"]])
              for row, group in units]
    for i in reversed(range(len(q["order"]))):
        result.sort(key=lambda r, i=i: r[1][i], reverse=q["order"][i][1])
    if q["limit"] is not None:
        result = result[:q["limit"]]
    return [f"rows {len(result)}"] + [" ".join(str(v) for v in values) for values, _ in result]


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    index = Index(kvtape.connect())
    try:
        index.session = Session(liftlog.connect(), handle, password)
    except liftlog.Denied:
        print("login denied")
        return
    out, tables = [], None
    for line in lines[1:]:
        words = line.split()
        if words[0] == "track":
            out += index.track(words[1])
        elif words[0] == "untrack":
            out += index.untrack(words[1])
        elif words[0] == "refresh":
            out += index.refresh()
        else:
            if tables is None:
                tables = index.tables()
            out += answer(line, tables)
            continue
        tables = None
    sys.stdout.write("".join(x + "\n" for x in out))


main()
