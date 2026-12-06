import random

from lr.libs import oracle

NAMES = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo", "kim", "lou", "mo", "ned", "ola", "pat",
         "quin", "rae", "sol", "tess", "uli", "vic", "wren", "xia", "yan", "zoe", "abe", "bea", "cal", "dot", "eli",
         "flo", "gil", "hana", "ike", "jun", "kai", "lia", "max", "nia", "oto", "pia", "rex", "sue", "tom", "una"]
ODD = ["a_rather_long_handle", "x_seventeen_chars", "2fast", "9lives"]
EXERCISES = [("squat", "legs"), ("bench", "chest"), ("deadlift", "back"), ("press", "shoulders"),
             ("clean", "full"), ("snatch", "full"), ("row", "back"), ("lunge", "legs")]
RESOURCES = ["platform", "rack_a", "rack_b", "hall", "barn", "studio", "dock", "loft"]
OTHERS = ["maint", "staff", "kids", "yoga", "judo"]
HOLIDAYS = ["harvest", "thaw", "ember", "quiet", "lanterns", "founding"]
CAMPS = ["spring", "s26", "fold_camp", "iron", "winter_camp_2026", "base", "peak_block"]
PAGE = 50
BATCH = 50
BOOKINGS = 20
TRIES = 3
INCOME = "income:camp"


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _before_year(y):
    n = y - 1
    return 365 * n + n // 6 - n // 90


def _day(y, m, d):
    return _before_year(y) + (m - 1) * 28 + d - 1


def _date_text(n):
    y = n // 365 + 1
    while _before_year(y) > n:
        y -= 1
    r = n - _before_year(y)
    return f"{y}.{r // 28 + 1:02d}.{r % 28 + 1:02d}"


class _Crash(Exception):
    """Stops an earlier run part way, as a crash would."""


class Session:
    def __init__(self, ll, c, handle, password):
        self.ll, self.c, self.handle, self.password = ll, c, handle, password
        self.tok = c.ll_login(handle, password)

    def __call__(self, fn, *args):
        while True:
            try:
                return fn(self.tok, *args)
            except self.ll.RateLimited:
                n = self(self.c.ll_retry_after)
                if n > 0:
                    self(self.c.ll_wait, n)
            except self.ll.Expired:
                self.tok = self.c.ll_login(self.handle, self.password)

    def every(self, fn, *args):
        items, cursor = [], ""
        while True:
            page, cursor = self(fn, *args, cursor, PAGE)
            items += page
            if not cursor:
                return items


class Run:
    """The workflow, driving one oracle client per library."""

    def __init__(self, fixtures, stdin, crash=None):
        self.ll, self.cr, self.lg = (oracle(x, fixtures[x]) for x in ("liftlog", "cronicle", "ledger"))
        self.c, self.k, self.g = self.ll.connect(), self.cr.connect(), self.lg.connect()
        self.cfg = {}
        for line in stdin.splitlines():
            f = line.split()
            if f:
                self.cfg[f[0]] = f[1:]
        cfg = self.cfg
        self.camp, self.date, self.currency = cfg["camp"][0], int(cfg["camp"][1]), cfg["camp"][2]
        self.days, self.length, self.threshold = int(cfg["days"][0]), int(cfg["length"][0]), int(cfg["cutoff"][1])
        self.tracks = {lv: {"res": cfg[lv][0], "n": int(cfg[lv][1]), "fee": int(cfg[lv][2]), "held": None,
                            "why": None} for lv in ("heavy", "light")}
        self.billed = self.booked = self.total = 0
        self.crash = crash

    def setup(self):
        ll, c, k = self.ll, self.c, self.k
        try:
            self.s = s = Session(ll, c, *self.cfg["coach"])
        except ll.Error as e:
            return f"coach: {e.kind}"
        me = s(c.ll_whoami)
        try:
            club = s(c.ll_club_find, self.cfg["club"][0])
        except ll.Error as e:
            return f"club: {e.kind}"
        try:
            self.exercise = s(c.ll_exercise_find, self.cfg["cutoff"][0]).id
        except ll.Error as e:
            return f"lift: {e.kind}"
        try:
            self.first = k.cr_day_number(k.cr_parse_date(self.cfg["start"][0]))
        except self.cr.Error as e:
            return f"start: {e.kind}"
        ids = [m.athlete for m in s.every(c.ll_club_members, club.id) if m.athlete != me]
        self.attendees = []
        for i in range(0, len(ids), BATCH):
            self.attendees += s(c.ll_athletes_get_many, ids[i:i + BATCH])
        return None

    def held(self, t):
        if t["held"] is None and t["why"] is None:
            since, till = self.first * 1000, (self.first + self.days) * 1000
            t["held"] = []
            try:
                while True:
                    page = self.k.cr_bookings(t["res"], since, till, BOOKINGS)
                    t["held"] += page
                    if len(page) < BOOKINGS:
                        break
                    since = page[-1].start + 1
            except self.cr.Error as e:
                t["held"], t["why"] = None, e.kind
        return t["held"]

    def book(self, t, handle, mine):
        k = self.k
        since = (mine[-1][1] // 1000 + 1) * 1000 if mine else self.first * 1000
        while len(mine) < t["n"]:
            try:
                start = k.cr_first_fit(t["res"], since, self.length)
            except self.cr.NotFound:
                return "full"
            except self.cr.Error as e:
                return e.kind
            if start // 1000 >= self.first + self.days:
                return "full"
            refused = 0
            while True:
                try:
                    bid = k.cr_book(t["res"], start, start + self.length, handle)
                    break
                except self.cr.Refused:
                    refused += 1
                    if refused == TRIES:
                        return "refused"
                except self.cr.Error as e:
                    return e.kind
            mine.append((bid, start))
            if self.crash is not None:
                self.crash -= 1
                if self.crash == 0:
                    raise _Crash()
            since = (start // 1000 + 1) * 1000
        return None

    def bill(self, account, key, amount):
        lg, g = self.lg, self.g
        draft = g.lg_new_draft("camp")
        try:
            g.lg_draft_add(draft, account, amount)
            g.lg_draft_add(draft, INCOME, -amount)
            for _ in range(TRIES):
                try:
                    return g.lg_post(draft, key, self.date)
                except lg.Retryable:
                    pass
            try:
                return g.lg_entry_by_key(key)
            except lg.NotFound:
                why = "retryable"
        except lg.Error as e:
            why = e.kind
        g.lg_draft_discard(draft)
        return why

    def athlete(self, a):
        ll, lg, c, g = self.ll, self.lg, self.c, self.g
        key = f"camp:{self.camp}:{a.handle}"
        try:
            return f"billed {g.lg_entry_by_key(key)}"
        except lg.NotFound:
            pass
        except lg.Error as e:
            return e.kind
        try:
            record = self.s(c.ll_record_find, a.id, self.exercise)
            level = "heavy" if record.grams >= self.threshold else "light"
        except ll.Denied:
            return "hidden"
        except ll.NotFound:
            level = "light"
        t = self.tracks[level]
        account = f"receivable:{a.handle}"
        try:
            if not g.lg_account_exists(account):
                g.lg_open_account(account, "asset", self.currency)
        except lg.Error as e:
            return e.kind
        held = self.held(t)
        if held is None:
            return f"unbooked {t['why']}"
        mine = [(b.id, b.start) for b in held if b.who == a.handle]
        before = len(mine)
        why = self.book(t, a.handle, mine)
        if why is None:
            amount = t["n"] * t["fee"]
            seq = self.bill(account, key, amount)
            if not isinstance(seq, str):
                self.billed += 1
                self.booked += len(mine) - before
                self.total += amount
                return f"{level} billed {seq} sessions " + " ".join(str(b) for b, _ in mine)
            why = seq
            what = "unbilled"
        else:
            what = "unbooked"
        for b, _ in mine:
            self.k.cr_cancel(b)
        return f"{what} {why}"

    def go(self):
        failed = self.setup()
        if failed:
            return failed + "\n"
        out = []
        for a in self.attendees:
            out.append(f"{a.handle}: {self.athlete(a)}")
        out.append(f"camp {self.camp} billed {self.billed} sessions {self.booked} total {self.total}")
        return _lines(out)


def solve(case):
    r = Run(case["fixtures"], case["stdin"])
    out = r.go()
    return {"stdout": out, "state": {"liftlog": r.c._dump(), "cronicle": r.k._dump(), "ledger": r.g._dump()},
            "calls": {"liftlog": r.c._calls, "cronicle": r.k._calls, "ledger": r.g._calls}}


class Site:
    """A liftlog site with a coach, a club and athletes' records, built by
    driving the oracle."""

    def __init__(self, rng, names, coach, lift, threshold, today=200):
        self.lib = oracle("liftlog", "")
        self.c = c = self.lib.connect()
        self.today = today
        self.pw, self.tok, self.ids = {}, {}, {}
        for h in [coach] + names:
            self.pw[h] = f"{h[:6]}-pw{rng.randint(1, 99)}"
            self.ids[h] = c.ll_register(h, self.pw[h], h.capitalize()[:20])
            self.tok[h] = c.ll_login(h, self.pw[h])
        self.coach = coach
        self.ex = {}
        for name, group in EXERCISES:
            self.ex[name] = c.ll_exercise_create(self.tok[coach], name, group)
        self.lift, self.threshold = lift, threshold
        for i, h in enumerate(names):
            r = rng.random()
            if r < 0.15:
                continue
            w = c.ll_workout_create(self.tok[h], rng.randint(1, 150), "Test")
            grams = threshold + rng.choice([-1, 0, 0, 1, 2500, -2500, -20000, 40000]) if r < 0.85 else \
                rng.randint(1, 80) * 2500
            c.ll_set_add(self.tok[h], w, self.ex[lift], max(0, grams), rng.randint(1, 8))
            other = rng.choice([x for x in self.ex if x != lift])
            c.ll_set_add(self.tok[h], w, self.ex[other], rng.randint(1, 80) * 2500, rng.randint(1, 8))

    def club(self, name, members, admins=()):
        c = self.c
        cid = c.ll_club_create(self.tok[self.coach], name, True)
        for h in members:
            c.ll_club_join(self.tok[h], cid)
        for h in admins:
            c.ll_club_set_role(self.tok[self.coach], cid, self.ids[h], "admin")
        return cid

    def hide(self, h, follows_coach):
        self.c.ll_athlete_set_hidden(self.tok[h], True)
        if follows_coach:
            self.c.ll_follow(self.tok[h], self.ids[self.coach])

    def text(self, config=()):
        return _lines([f"today {self.today}", *config]) + self.c._dump()


class Calendar:
    """A cronicle store with two camp resources and other people's bookings."""

    def __init__(self, rng, first, days, resources, busy=0.5):
        self.lib = oracle("cronicle", "")
        self.c = c = self.lib.connect()
        self.res = resources
        for name in resources:
            opens = rng.choice([0, 100, 200, 250])
            closes = rng.choice([1000, 900, 800, opens + 500])
            c.cr_add_resource(name, opens, closes)
            for w in rng.sample(range(9), rng.choice([0, 1, 1, 2])):
                c.cr_set_rest(name, w, True)
        for _ in range(rng.randint(0, 2)):
            try:
                c.cr_add_holiday(c.cr_date_of(first + rng.randint(0, days)), rng.choice(HOLIDAYS))
            except self.lib.Error:
                pass
        for name in resources:
            for n in range(first - 2, first + days + 2):
                if rng.random() > busy:
                    continue
                for _ in range(rng.randint(1, 3)):
                    a = n * 1000 + rng.randint(0, 19) * 50
                    try:
                        c.cr_book(name, a, a + rng.choice([50, 100, 200, 300]), rng.choice(OTHERS))
                    except self.lib.Error:
                        pass
            if rng.random() < 0.3:
                n = first + rng.randint(0, days)
                try:
                    c.cr_add_blackout(name, n * 1000 + rng.randint(0, 10) * 50, n * 1000 + rng.randint(11, 20) * 50)
                except self.lib.Error:
                    pass

    def text(self, flaky=()):
        return _text_without(self.c._dump(), "tries ") + "".join(f"flaky {r} {n}\n" for r, n in flaky)


class Books:
    """A ledger store with receivables and camp income, built by driving the oracle."""

    def __init__(self, rng, currency, opened=()):
        self.lib = oracle("ledger", "")
        self.c = c = self.lib.connect()
        c.lg_add_currency(currency, 2)
        if currency != "USD":
            c.lg_add_currency("USD", 2)
        for name, kind in (("assets", "asset"), ("assets:bank", "asset"), ("receivable", "asset"),
                           ("income", "income"), (INCOME, "income"), ("income:shop", "income")):
            c.lg_open_account(name, kind, currency)
        for h in opened:
            c.lg_open_account(f"receivable:{h}", "asset", currency)
        for i in range(rng.randint(1, 3)):
            d = c.lg_new_draft("shop")
            amt = rng.randint(100, 9000)
            c.lg_draft_add(d, "assets:bank", amt)
            c.lg_draft_add(d, "income:shop", -amt)
            c.lg_post(d, f"shop:{i}", 20260101 + i)

    def text(self, faults=()):
        return _text_without(self.c._dump(), "attempts ") + "".join(f"fault {n} {how}\n" for n, how in faults)


def _text_without(text, prefix):
    return "".join(x + "\n" for x in text.splitlines() if not x.startswith(prefix))


def _stdin(coach, pw, club, camp, date, currency, start, days, length, lift, grams, heavy, light):
    return _lines([f"coach {coach} {pw}", f"club {club}", f"camp {camp} {date} {currency}", f"start {start}",
                   f"days {days}", f"length {length}", f"cutoff {lift} {grams}", "heavy " + " ".join(map(str, heavy)),
                   "light " + " ".join(map(str, light))])


def _earlier(fixtures, stdin, crash):
    """The stores after an earlier run of the same camp that stopped after
    `crash` bookings (or finished, with crash None)."""
    r = Run(fixtures, stdin, crash)
    try:
        r.go()
    except _Crash:
        pass
    return r


def _world(rng, n):
    names = sorted(rng.sample(NAMES, n))
    if rng.random() < 0.15:
        names = sorted(set(names[:-1] + [rng.choice(ODD)]))
    coach = rng.choice([x for x in ["coach", "trainer", "boss"]])
    lift = rng.choice([x for x, _ in EXERCISES])
    threshold = rng.randint(40, 160) * 1000
    site = Site(rng, names, coach, lift, threshold)
    members = [h for h in names if rng.random() < 0.9]
    site.club("camp_club", members, admins=[h for h in members if rng.random() < 0.1])
    if rng.random() < 0.3:
        site.club("other_club", [h for h in names if rng.random() < 0.5])
    for h in names:
        if rng.random() < 0.2:
            site.hide(h, rng.random() < 0.5)
    return site, names, members


def hidden(rng):
    cases = []
    for n in range(40):
        big = n >= 34
        site, names, members = _world(rng, rng.randint(3, 8) if not big else rng.randint(30, 44))
        year = rng.choice([17, 18, 179, 180, 414, 1080, 2022])
        first = _day(year, rng.randint(1, 13), rng.randint(1, 28))
        days = rng.randint(2, 9) if not big else rng.randint(8, 14)
        resources = rng.sample(RESOURCES, 2)
        cal = Calendar(rng, first, days, resources, busy=rng.choice([0.1, 0.3, 0.6] if not big else [0.1, 0.2]))
        currency = rng.choice(["USD", "USD", "EUR"])
        opened = [h for h in names if rng.random() < 0.3 and len(h) <= 16 and h[0].isalpha()]
        books = Books(rng, currency, opened)
        camp = rng.choice(CAMPS)
        date = rng.choice([20260315, 20260402, 20260228])
        length = rng.choice([50, 100, 150, 200, 300] if not big else [50, 50, 100])
        heavy = [resources[0], rng.randint(1, 4 if not big else 3), rng.randint(5, 40) * 500]
        light = [resources[1], rng.randint(1, 3), rng.randint(5, 30) * 500]
        if rng.random() < 0.15:
            light[0] = resources[0]
        cur = currency if rng.random() < 0.95 else "JPY"
        start = _date_text(first)
        coach, pw, club, lift, grams = site.coach, site.pw[site.coach], "camp_club", site.lift, site.threshold
        r = rng.random()
        if r < 0.03:
            pw += "x"
        elif r < 0.06:
            club = "no_such_club"
        elif r < 0.09:
            lift = "jerk"
        elif r < 0.12:
            start = rng.choice([f"{year}.14.02" if year % 6 or year % 90 == 0 else f"{year}.13.29", "1.1.1"])
        elif r < 0.15:
            heavy[0] = "nowhere"
        stdin = _stdin(coach, pw, club, camp, date, cur, start, days, length, lift, grams, heavy, light)
        fx = {"liftlog": site.text(), "cronicle": cal.text(), "ledger": books.text()}
        if rng.random() < 0.6:
            e = _earlier(fx, stdin, rng.choice([None, rng.randint(1, 3 * len(names) + 1)]))
            cal.c, books.c = e.k, e.g
        if rng.random() < 0.1:
            books.c._accounts[INCOME].closed = True
        if rng.random() < 0.05:
            books.c.lg_close_period(date // 100)
        if rng.random() < 0.3:
            d = books.c.lg_new_draft("stale")
            books.c.lg_draft_add(d, "assets:bank", rng.randint(1, 99))
        config = []
        if rng.random() < 0.7:
            config.append(f"limit {rng.randint(3, 8)} {rng.randint(6, 12)}")
        if rng.random() < 0.6:
            config.append(f"ttl {rng.randint(4, 12)}")
        flaky = []
        for res in resources:
            k = 0
            while k < 3 * len(names) * 4:
                k += 1
                if rng.random() < rng.choice([0.0, 0.1, 0.3]):
                    run = rng.choice([1, 1, 2, 3])
                    flaky += [(res, k + i) for i in range(run)]
                    k += run
        attempts = len(names) * 3 + 3
        density = rng.choice([0.0, 0.1, 0.3, 0.5])
        kinds = rng.choice([["fail", "lost"], ["fail", "fail", "lost"], ["lost"]])
        faults = [(k, rng.choice(kinds)) for k in range(1, attempts + 1) if rng.random() < density]
        cases.append({"stdin": stdin, "fixtures": {"liftlog": site.text(config), "cronicle": cal.text(flaky),
                                                   "ledger": books.text(faults)}})
    return cases



def _default():
    rng = random.Random("d16-x-camp")
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo"]
    site = Site(rng, names, "coach", "squat", 100000)
    site.club("camp_club", names[:9], admins=["cy"])
    site.club("other_club", ["jo", "ann"])
    site.hide("eve", False)
    site.hide("gus", True)
    first = _day(414, 13, 20)
    cal = Calendar(rng, first, 8, ["platform", "rack_a"], busy=0.4)
    books = Books(rng, "USD", ["ann", "bo"])
    pw = site.pw["coach"]
    inputs = [
        _stdin("coach", pw, "camp_club", "spring", 20260315, "USD", "414.13.20", 8, 200, "squat", 100000,
               ["platform", 3, 4000], ["rack_a", 2, 2500]),
        _stdin("coach", pw, "camp_club", "fold_camp", 20260316, "USD", "414.13.24", 4, 300, "deadlift", 150000,
               ["platform", 2, 5000], ["rack_a", 3, 3000]),
        _stdin("coach", pw, "camp_club", "winter_camp_2026", 20260317, "USD", "414.13.20", 8, 100, "squat", 100000,
               ["platform", 1, 4000], ["rack_a", 1, 2500]),
        _stdin("coach", pw, "other_club", "spring", 20260318, "USD", "414.13.20", 8, 200, "squat", 100000,
               ["platform", 3, 4000], ["rack_a", 2, 2500]),
        _stdin("coach", pw + "x", "camp_club", "spring", 20260315, "USD", "414.13.20", 8, 200, "squat", 100000,
               ["platform", 3, 4000], ["rack_a", 2, 2500]),
    ]
    fx = {"liftlog": site.text(), "cronicle": cal.text(), "ledger": books.text()}
    e = _earlier(fx, inputs[0], 5)
    cal.c, books.c = e.k, e.g
    d = books.c.lg_new_draft("stale")
    books.c.lg_draft_add(d, "assets:bank", 42)
    fixtures = {"liftlog": site.text(["limit 5 8", "ttl 9"]),
                "cronicle": cal.text([("platform", 3), ("platform", 4), ("rack_a", 2), ("rack_a", 7),
                                      ("rack_a", 8), ("rack_a", 9)]),
                "ledger": books.text([(2, "fail"), (3, "lost"), (6, "fail"), (7, "fail"), (8, "fail")])}
    return fixtures, inputs


FIXTURES, INPUTS = _default()


def public():
    return [{"stdin": s, "fixtures": dict(FIXTURES)} for s in INPUTS]
