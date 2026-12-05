import random

from lr.libs import oracle

NAMES = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo", "kim", "lou", "mo", "ned", "ola", "pat",
         "quin", "rae", "sol", "tess", "uli", "vic", "wren", "xia", "yan", "zoe"]
EXERCISES = [("squat", "legs"), ("bench", "chest"), ("deadlift", "back"), ("row", "back"), ("press", "shoulders"),
             ("curl", "arms"), ("lunge", "legs"), ("dip", "chest"), ("pullup", "back"), ("snatch", "full"),
             ("clean", "full"), ("carry", "core"), ("step_up", "legs"), ("shrug", "back")]
TITLES = ["Legs", "Push", "Pull", "Full", "Easy", "Heavy", "Test", "Bulk", "Deload", "Am.Session"]
OTHER_TAGS = ["legs", "pr", "travel", "gym", "home"]
TAG = "booked"
UNIT = "KGR"
POOL = "pool"
TRIES = 3
BATCH = 20
PAGE = 50


def _lines(xs):
    return "".join(x + "\n" for x in xs)


class World:
    """A random site, built by driving the oracle so that every record and
    count is one the library itself would produce."""

    def __init__(self, rng, names, exercises=6, today=60):
        self.rng = rng
        self.today = today
        self.lib = oracle("liftlog", "")
        self.c = c = self.lib.connect()
        self.handles = list(names)
        self.ids, self.tok, self.pw = {}, {}, {}
        for h in self.handles:
            self.pw[h] = f"{h}-pw{rng.randint(1, 99)}"
            self.ids[h] = c.ll_register(h, self.pw[h], h.capitalize())
            self.tok[h] = c.ll_login(h, self.pw[h])
        self.exercises = {}
        for name, group in rng.sample(EXERCISES, exercises):
            self.exercises[name] = c.ll_exercise_create(self.tok[self.handles[0]], name, group)

    def workout(self, h, day, nsets, key="", tags=()):
        c, rng = self.c, self.rng
        w = c.ll_workout_create(self.tok[h], day, rng.choice(TITLES))
        if key:
            c._workouts[w].key = key
        names = rng.sample(sorted(self.exercises), min(len(self.exercises), rng.randint(1, 3)))
        for _ in range(nsets):
            grams = rng.choice([rng.randint(4, 60) * 2500, rng.randint(1, 400) * 500, 0, 20000])
            c.ll_set_add(self.tok[h], w, self.exercises[rng.choice(names)], grams, rng.randint(1, 15))
        for t in tags:
            c.ll_workout_tag(self.tok[h], w, t)
        return w

    def load(self, w):
        return sum(s.grams * s.reps for s in self.c._sets.values() if s.workout == w) // 1000

    def text(self, config=()):
        return _lines([f"today {self.today}", *config]) + self.c._dump()


class Books:
    """A ledger store built by driving the oracle."""

    def __init__(self):
        self.lib = oracle("ledger", "")
        self.c = self.lib.connect()

    def post(self, date, key, memo, *lines):
        d = self.c.lg_new_draft(memo)
        for a, v in lines:
            self.c.lg_draft_add(d, a, v)
        return self.c.lg_post(d, key, date)

    def text(self, faults=()):
        body = "".join(x + "\n" for x in self.c._dump().splitlines() if not x.startswith("attempts "))
        return body + "".join(f"fault {n} {how}\n" for n, how in faults)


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


def _all(s, fn, *args):
    items, cursor = [], ""
    while True:
        page, cursor = s(fn, *args, cursor, PAGE)
        items += page
        if not cursor:
            return items


def _post(lg, g, draft, key, date):
    """The new entry's sequence number and the posts it took, or None after
    every try failed without a commit."""
    for tries in range(1, TRIES + 1):
        try:
            return g.lg_post(draft, key, date), tries
        except lg.Retryable:
            pass
    try:
        return g.lg_entry_by_key(key), TRIES
    except lg.NotFound:
        return None


def solve(case):
    ll = oracle("liftlog", case["fixtures"]["liftlog"])
    c = ll.connect()
    lg = oracle("ledger", case["fixtures"]["ledger"])
    g = lg.connect()
    lines = [x.split() for x in case["stdin"].splitlines() if x.strip()]
    date = int(lines[0][1])
    out, posted, found, total = [], 0, 0, 0
    for _, handle, password, first, last in lines[1:]:
        try:
            s = Session(ll, c, handle, password)
        except ll.Denied:
            out.append(f"{handle}: login denied")
            continue
        account = f"load:{handle}"
        try:
            if not g.lg_account_exists(account):
                g.lg_open_account(account, "expense", UNIT)
                out.append(f"{handle}: opened {account}")
        except lg.Error as e:
            out.append(f"{handle}: {e.kind}")
            continue
        me = s(c.ll_whoami)
        try:
            workouts = _all(s, c.ll_workouts_list, me, int(first), int(last))
        except ll.Invalid:
            out.append(f"{handle}: invalid")
            continue
        workouts = [w for w in workouts if w.key]
        booked = {w.id for w in _all(s, c.ll_workouts_tagged, me, TAG)} if workouts else set()
        result, todo = {}, []
        for w in workouts:
            if w.id in booked:
                result[w.id] = "booked"
                continue
            try:
                seq = g.lg_entry_by_key(f"train:{handle}:{w.key}")
            except lg.Invalid:
                result[w.id] = "invalid"
                continue
            except lg.NotFound:
                todo.append(w)
                continue
            s(c.ll_workout_tag, w.id, TAG)
            result[w.id] = f"found {seq}"
            found += 1
        load = {w.id: 0 for w in todo}
        ids = [w.id for w in todo if w.sets]
        for i in range(0, len(ids), BATCH):
            for st in s(c.ll_sets_for_workouts, ids[i:i + BATCH]):
                load[st.workout] += st.grams * st.reps
        for w in todo:
            amount = load[w.id] // 1000
            if amount == 0:
                result[w.id] = "no load"
                continue
            key = f"train:{handle}:{w.key}"
            draft = g.lg_new_draft(f"w{w.id}")
            try:
                g.lg_draft_add(draft, account, amount)
                g.lg_draft_add(draft, POOL, -amount)
                done = _post(lg, g, draft, key, date)
            except lg.Error as e:
                g.lg_draft_discard(draft)
                result[w.id] = e.kind
                continue
            if done is None:
                g.lg_draft_discard(draft)
                result[w.id] = "gave up"
                continue
            s(c.ll_workout_tag, w.id, TAG)
            result[w.id] = f"posted {done[0]} tries {done[1]}"
            posted += 1
            total += amount
        out += [f"{handle} {w.key}: {result[w.id]}" for w in workouts]
    out.append(f"posted {posted} found {found} load {total}")
    return {"stdout": _lines(out), "state": {"liftlog": c._dump(), "ledger": g._dump()},
            "calls": {"liftlog": c._calls, "ledger": g._calls}}


def _books(rng, handles, missing=(), extra=True):
    b = Books()
    c = b.c
    c.lg_add_currency("USD", 2)
    c.lg_add_currency(UNIT, 0)
    c.lg_open_account("load", "expense", UNIT)
    c.lg_open_account(POOL, "equity", UNIT)
    for h in handles:
        if h not in missing:
            c.lg_open_account(f"load:{h}", "expense", UNIT)
    if extra:
        for name, kind in (("assets", "asset"), ("assets:bank", "asset"), ("expenses", "expense"),
                           ("expenses:gym", "expense")):
            c.lg_open_account(name, kind, "USD")
        for i in range(rng.randint(1, 4)):
            amt = rng.randint(1000, 9000)
            b.post(20260101 + i, f"fee:{i}", "gym", ("expenses:gym", amt), ("assets:bank", -amt))
    return b


def _history(rng, w, b, h, keyed, booked_share=0.4, found_share=0.2):
    """Posts and tags what an earlier run of the sync finished for h."""
    for wid, key in keyed:
        r = rng.random()
        amount = w.load(wid)
        if not amount or r > booked_share + found_share or not key.startswith("dev-"):
            continue
        b.post(20260201 + rng.randint(0, 27), f"train:{h}:{key}", f"w{wid}", (f"load:{h}", amount), (POOL, -amount))
        if r < booked_share:
            w.c.ll_workout_tag(w.tok[h], wid, TAG)


def _default():
    rng = random.Random("c57-x-sync")
    w = World(rng, ["ann", "bo", "cy", "dee"], exercises=6, today=60)
    keys = {}
    plan = {
        "ann": [("garmin-01", 3, 2), ("", 4, 2), ("garmin-02", 6, 3), ("garmin-03", 9, 2), ("Strava-9", 11, 1),
                ("garmin-04", 13, 0), ("garmin-05", 15, 3), ("garmin-06", 18, 2), ("garmin-07", 22, 4),
                ("garmin-08", 27, 1)],
        "bo": [("polar-1", 5, 2), ("polar-2", 8, 3), ("", 9, 1), ("polar-3", 12, 2)],
        "cy": [("band-1", 7, 2), ("band-2", 14, 1)],
        "dee": [("dee-1", 10, 2)],
    }
    for h, rows in plan.items():
        for key, day, n in rows:
            wid = w.workout(h, day, n, key=key, tags=["legs"] if day % 3 == 0 else ())
            keys.setdefault(h, []).append((wid, key))
    b = _books(rng, ["ann", "cy", "dee"], extra=True)
    ann = dict((k, i) for i, k in keys["ann"])
    for key, tag in (("garmin-01", True), ("garmin-02", True), ("garmin-03", False)):
        wid = ann[key]
        b.post(20260301, f"train:ann:{key}", f"w{wid}", ("load:ann", w.load(wid)), (POOL, -w.load(wid)))
        if tag:
            w.c.ll_workout_tag(w.tok["ann"], wid, TAG)
    d = b.c.lg_new_draft("stale")
    b.c.lg_draft_add(d, "load:ann", 5)
    b.c.lg_close_account("load:cy")
    return w, b


DEFAULT_WORLD, DEFAULT_BOOKS = _default()
FIXTURES = {
    "liftlog": DEFAULT_WORLD.text(["limit 4 7", "ttl 6"]),
    "ledger": DEFAULT_BOOKS.text([(2, "fail"), (3, "lost"), (5, "fail"), (6, "fail"), (7, "fail"), (9, "lost"),
                                  (10, "fail")]),
}


def _case(stdin, fixtures=None):
    return {"stdin": stdin, "fixtures": dict(fixtures or FIXTURES)}


def public():
    pw = DEFAULT_WORLD.pw
    return [
        _case(_lines(["date 20260315", f"athlete ann {pw['ann']} 0 60"])),
        _case(_lines(["date 20260316", f"athlete bo {pw['bo']} 0 60", f"athlete cy {pw['cy']} 0 60",
                      f"athlete dee {pw['ann']} 0 60", f"athlete ann {pw['ann']} 10 20"])),
        _case(_lines(["date 20260317", f"athlete ann {pw['ann']} 20 10", f"athlete dee {pw['dee']} 0 60",
                      f"athlete ann {pw['ann']} 0 15", f"athlete ann {pw['ann']} 0 60"])),
        _case(_lines(["date 20260318", f"athlete eve {pw['ann']} 0 60", f"athlete bo {pw['bo']} 9 9",
                      f"athlete bo {pw['bo']} 0 60", f"athlete bo {pw['bo']} 0 60"])),
        _case(_lines(["date 20260319", f"athlete ann {pw['ann']} 0 60", f"athlete ann {pw['ann']} 0 60"])),
    ]


def hidden(rng):
    cases = []
    for n in range(45):
        count = rng.randint(2, 6)
        names = sorted(rng.sample(NAMES, count))
        if rng.random() < 0.1:
            names[0] = rng.choice(["a_very_long_handle_x", "x9"])
            names = sorted(set(names))
        w = World(rng, names, exercises=rng.randint(3, 8), today=90)
        keyed = {h: [] for h in names}
        big = n >= 38
        for h in names:
            for i in range(rng.randint(0, 60 if big else 12)):
                r = rng.random()
                key = "" if r < 0.2 else f"dev-{i}"
                if 0.97 < r:
                    key = rng.choice(["Dev-X", "k" * 32])
                tags = [t for t in OTHER_TAGS if rng.random() < 0.15]
                wid = w.workout(h, rng.randint(0, 80), rng.choice([1, 1, 2, 3, 4]) if r < 0.95 else 0, key=key,
                                tags=tags)
                if key:
                    keyed[h].append((wid, key))
        missing = {h for h in names if rng.random() < 0.25 or len(h) > 16}
        b = _books(rng, names, missing=missing, extra=rng.random() < 0.6)
        date = rng.choice([20260315, 20260401, 20260228])
        for h in names:
            if h not in missing:
                _history(rng, w, b, h, keyed[h])
        for _ in range(rng.choice([0, 0, 1, 3, 6])):
            d = b.c.lg_new_draft("stale")
            if rng.random() < 0.5:
                b.c.lg_draft_add(d, POOL, rng.randint(1, 99))
        for h in names:
            if h not in missing and rng.random() < 0.08:
                acct = f"load:{h}"
                bal = b.c.lg_balance(acct, b.c.lg_last_seq())
                if bal:
                    b.post(20260130, "", "fix", (POOL, bal), (acct, -bal))
                b.c.lg_close_account(acct)
        if rng.random() < 0.05:
            b.c.lg_close_period(date // 100)
        attempts = sum(len(v) for v in keyed.values()) * 3 + 3
        density = rng.choice([0.0, 0.1, 0.3, 0.5, 0.8])
        kinds = rng.choice([["fail", "lost"], ["fail", "fail", "lost"], ["lost"]])
        faults = [(k, rng.choice(kinds)) for k in range(1, attempts + 1) if rng.random() < density]
        config = []
        if rng.random() < 0.7:
            config.append(f"limit {rng.randint(2, 6)} {rng.randint(6, 12)}")
        if rng.random() < 0.6:
            config.append(f"ttl {rng.randint(3, 9)}")
        rows = [f"date {date}"]
        for _ in range(rng.randint(1, len(names) + 2)):
            h = rng.choice(names)
            pw = w.pw[h] if rng.random() < 0.93 else w.pw[h] + "x"
            if rng.random() < 0.04:
                h = "nobody"
            first = rng.choice([0, 0, rng.randint(0, 40)])
            last = rng.choice([90, rng.randint(first, 90)])
            if rng.random() < 0.04:
                first, last = last + 1, first
            rows.append(f"athlete {h} {pw} {first} {last}")
        # A run that never reaches the books leaves no ledger state to compare.
        h = rng.choice(names)
        rows.insert(rng.randint(1, len(rows)), f"athlete {h} {w.pw[h]} 0 90")
        cases.append(_case(_lines(rows), {"liftlog": w.text(config), "ledger": b.text(faults)}))
    return cases
