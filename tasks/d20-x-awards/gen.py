import random

from lr.libs import oracle

NAMES = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo", "kim", "lou", "mo", "ned", "ola", "pat",
         "quin", "rae", "sol", "tess", "uli", "vic", "wren", "xia", "yan", "zoe", "abe", "bea", "cal", "dot", "eli",
         "flo", "gil", "hana", "ike", "jun", "kai", "lia", "max", "nia", "oto", "pia", "rex", "sue", "tom", "una"]
EXERCISES = [("squat", "legs"), ("bench", "chest"), ("deadlift", "back"), ("press", "shoulders"),
             ("clean", "full"), ("snatch", "full"), ("row", "back"), ("lunge", "legs")]
COUNTRIES = [("AT", 4, 2), ("DE", 5, 1), ("FR", 5, 2), ("IT", 5, 3), ("NL", 4, 1), ("PT", 4, 4), ("SE", 5, 5)]
CITIES = ["berlin", "lyon", "rome", "porto", "malmo", "graz", "utrecht", "bremen", "turin", "nice"]
CARRIERS = ["arrow", "comet", "kite", "pony", "swift"]
SERVICES = ["economy", "rapid", "ground", "priority"]
ACCOUNTS = ["club", "barbell", "iron_co", "gym_fund"]
PREFIXES = ["aw", "may_", "cert", "medal_x", "jun26_"]
PAGE = 50
BATCH = 50
TRIES = 3


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _postal(rng, digits):
    return "".join(str(rng.randrange(10)) for _ in range(digits))


def _without(text, *prefixes):
    return "".join(x + "\n" for x in text.splitlines() if not x.startswith(prefixes))


class _Crash(Exception):
    """Stops an earlier run part way, as a crash would."""


class _Counted:
    """Forwards calls to a client or builder, crashing the run before the
    call that would exceed its budget."""

    def __init__(self, run, target, builder):
        self._run, self._target, self._builder = run, target, builder

    def __getattr__(self, name):
        fn = getattr(self._target, name)

        def call(*args):
            self._run.spend()
            got = fn(*args)
            return _Counted(self._run, got, self._builder) if isinstance(got, self._builder) else got
        return call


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
        self.ll, self.dw, self.pp = (oracle(x, fixtures[x]) for x in ("liftlog", "docweave", "parcelpost"))
        self.raw = (self.ll.connect(), self.dw.connect(), self.pp.connect())
        self.budget, self.spent, self.marks = crash, 0, []
        if crash is None:
            self.c, self.d, self.p = self.raw
        else:
            self.c, self.d, self.p = (_Counted(self, x, self.dw.Builder) for x in self.raw)
        self.cfg, self.address = {}, {}
        for line in stdin.splitlines():
            f = line.split()
            if f and f[0] == "address":
                self.address.setdefault(f[1], f[2])
            elif f:
                self.cfg[f[0]] = f[1:]
        cfg = self.cfg
        self.lift, self.since, self.prefix = cfg["lift"][0], int(cfg["since"][0]), cfg["prefix"][0]
        self.account, self.origin, self.carrier, self.service = cfg["post"]
        self.medal = [int(x) for x in cfg["medal"]]
        self.budget_cents, self.top = int(cfg["budget"][0]), int(cfg["winners"][0])
        self.shipped = self.postage = self.noted = 0

    def spend(self):
        if self.spent == self.budget:
            raise _Crash()
        self.spent += 1

    def mark(self):
        self.marks.append(self.spent)

    def setup(self):
        ll, c = self.ll, self.c
        try:
            self.s = s = Session(ll, c, *self.cfg["coach"])
        except ll.Error as e:
            return f"coach: {e.kind}"
        self.me = s(c.ll_whoami)
        try:
            club = s(c.ll_club_find, self.cfg["club"][0])
        except ll.Error as e:
            return f"club: {e.kind}"
        try:
            self.exercise = s(c.ll_exercise_find, self.lift).id
        except ll.Error as e:
            return f"lift: {e.kind}"
        ids = [m.athlete for m in s.every(c.ll_club_members, club.id) if m.athlete != self.me]
        self.people = []
        for i in range(0, len(ids), BATCH):
            self.people += s(c.ll_athletes_get_many, ids[i:i + BATCH])
        return None

    def rank(self):
        ranked, hidden = [], 0
        for a in self.people:
            try:
                records = self.s.every(self.c.ll_records_since, a.id, self.since)
            except self.ll.Denied:
                hidden += 1
                continue
            for r in records:
                if r.exercise == self.exercise:
                    ranked.append((a, r))
        ranked.sort(key=lambda x: (-x[1].grams, x[1].day, x[0].id))
        return ranked, hidden

    def certificate(self, name, handle, place, grams):
        """Builds the certificate; raises the docweave failure that ends it."""
        dw, d = self.dw, self.d
        for build in range(TRIES):
            b = d.dw_begin(name)
            try:
                b.dw_attr("who", handle)
                b.dw_attr("place", str(place))
                b.dw_attr("grams", str(grams))
                b.dw_open_section(f"Place {place}")
                b.dw_para(f"{handle} lifted {grams} g")
                b.dw_close_section()
            except dw.Broken:
                b.dw_abandon()
                if build == TRIES - 1:
                    raise
                continue
            except dw.Error:
                b.dw_abandon()
                raise
            for n in range(TRIES):
                try:
                    b.dw_commit()
                    self.mark()
                    return
                except dw.Busy:
                    if n == TRIES - 1:
                        b.dw_abandon()
                        raise

    def buy(self, parcel):
        p, pp = self.p, self.pp
        quote = p.pp_get_quote(parcel, self.carrier, self.service)
        price = p.pp_quote_price(quote)
        if price > self.budget_cents:
            return None, "dear"
        failed = 0
        while True:
            try:
                label = p.pp_buy_label(quote)
                self.mark()
                return label, price
            except pp.Retryable:
                failed += 1
                if failed == TRIES:
                    raise
            except pp.Expired:
                quote = p.pp_get_quote(parcel, self.carrier, self.service)

    def ship(self, doc, root, attrs, handle):
        """The shipping part of a winner's line."""
        d, p, pp = self.d, self.p, self.pp
        if "label" in attrs:
            return f"sent {p.pp_label_tracking('L' + attrs['label'])}"
        to = self.address.get(handle)
        if to is None:
            return "noaddress"
        parcel = None
        if "parcel" in attrs:
            parcel = "P" + attrs["parcel"]
            try:
                status = p.pp_parcel_status(parcel)
            except pp.NotFound:
                status = "cancelled"
            if status == "cancelled":
                parcel = None
            elif status != "created":
                label = p.pp_parcel_label(parcel)
                d.dw_set_attr(doc, root, "label", label[1:])
                self.shipped += 1
                return f"shipped {p.pp_label_tracking(label)}"
        if parcel is None:
            try:
                parcel = p.pp_create_parcel(self.account, *self.medal)
            except pp.Error as e:
                return f"unshipped {e.kind}"
            self.mark()
            d.dw_set_attr(doc, root, "parcel", parcel[1:])
        try:
            p.pp_set_route(parcel, self.origin, to)
            label, price = self.buy(parcel)
        except pp.Error as e:
            label, price = None, e.kind
        if label is None:
            p.pp_cancel_parcel(parcel)
            d.dw_del_attr(doc, root, "parcel")
            return f"unshipped {price}"
        d.dw_set_attr(doc, root, "label", label[1:])
        self.shipped += 1
        self.postage += price
        return f"shipped {p.pp_label_tracking(label)}"

    def mine(self, record, text):
        """The id of a comment of yours with the text on the record, or None."""
        for x in self.s.every(self.c.ll_comments_list, "record", record):
            if x.author == self.me and x.text == text:
                return x.id
        return None

    def comment(self, doc, root, attrs, record, place, grams):
        """The comment part of a winner's line."""
        ll, c = self.ll, self.c
        if "comment" in attrs:
            return f"comment {attrs['comment']}"
        text = f"Place {place} in {self.lift}: {grams} g"
        try:
            cid = self.mine(record, text)
            posts = 0
            while cid is None:
                try:
                    cid = self.s(c.ll_comment_post, "record", record, text)
                    self.mark()
                except ll.Retryable as e:
                    posts += 1
                    cid = self.mine(record, text)
                    if cid is None and posts == TRIES:
                        raise e
        except ll.Error as e:
            return f"uncommented {e.kind}"
        self.d.dw_set_attr(doc, root, "comment", str(cid))
        self.noted += 1
        return f"comment {cid}"

    def winner(self, place, a, r):
        d, dw = self.d, self.dw
        doc = f"{self.prefix}{a.id}"
        head = f"{a.handle}: place {place} {r.grams} g doc {doc}"
        try:
            if d.dw_exists(doc):
                made = "kept"
            else:
                self.certificate(doc, a.handle, place, r.grams)
                made = "made"
        except dw.Error as e:
            return f"{head} {e.kind}"
        root = d.dw_root(doc)
        attrs = dict(d.dw_attrs(doc, root))
        if attrs.get("who") != a.handle:
            return f"{head} taken"
        ship = self.ship(doc, root, attrs, a.handle)
        note = self.comment(doc, root, attrs, r.id, place, r.grams)
        return f"{head} {made} {ship} {note}"

    def go(self):
        failed = self.setup()
        if failed:
            return failed + "\n"
        ranked, hidden = self.rank()
        out = [f"ranked {len(ranked)} hidden {hidden}"]
        winners = ranked[:self.top]
        for place, (a, r) in enumerate(winners, 1):
            out.append(self.winner(place, a, r))
        try:
            balance = self.p.pp_balance(self.account)
        except self.pp.Error as e:
            balance = e.kind
        out.append(f"awarded {len(winners)} shipped {self.shipped} postage {self.postage} noted {self.noted} "
                   f"balance {balance}")
        return _lines(out)


def solve(case):
    r = Run(case["fixtures"], case["stdin"])
    out = r.go()
    c, d, p = r.raw
    return {"stdout": out, "state": {"liftlog": c._dump(), "docweave": d._dump(), "parcelpost": p._dump()},
            "calls": {"liftlog": c._calls, "docweave": d._calls, "parcelpost": p._calls}}


class Site:
    """A liftlog site with a coach, a club and athletes' records, built by
    driving the oracle."""

    def __init__(self, rng, names, coach, workouts=(0, 1, 2, 2, 3), today=200):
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
        self.records = {}
        for h in names:
            for _ in range(rng.choice(workouts)):
                w = c.ll_workout_create(self.tok[h], rng.randint(1, 190), "Test")
                for name in rng.sample(list(self.ex)[:4], rng.randint(1, 3)):
                    grams = rng.choice([rng.randint(8, 60) * 2500, 100000, 120000, 140000])
                    c.ll_set_add(self.tok[h], w, self.ex[name], grams, rng.randint(1, 8))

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


class Depot:
    """A parcelpost store with the club's account and addresses, built by
    driving the oracle."""

    def __init__(self, rng, account, ttl, carriers, services, countries, people, down=(), funds=(30, 150)):
        zones = sorted({z for _, _, z in countries})
        span = 1 + zones[-1] - zones[0]
        head = [f"ttl {ttl}", "seq 0"]
        head += [f"country {cc} {d} {z}" for cc, d, z in countries]
        head += [f"carrier {c} up" for c in carriers]
        for c in carriers:
            for s in sorted(services[c]):
                base, per_kg = rng.randint(3, 9) * 50, rng.randint(4, 15) * 10
                for z in range(1, span + 1):
                    if z == 1 or rng.random() < 0.9:
                        head.append(f"rate {c} {s} {z} {base + 75 * (z - 1)} {per_kg + 15 * (z - 1)}")
        self.lib = oracle("parcelpost", _lines(head))
        self.c = c = self.lib.connect()
        self.account = account
        self.home = {}
        for a in (account, "other"):
            c.pp_open_account(a)
            c.pp_deposit(a, rng.randint(*funds) * 100)
        self.origin = self.add(rng, account, countries)
        self.stray = self.add(rng, "other", countries)
        for h in people:
            self.home[h] = self.add(rng, account, countries)
        self.down = list(down)

    def add(self, rng, account, countries):
        cc, d, _ = rng.choice(countries)
        return self.c.pp_add_address(account, cc, _postal(rng, d), rng.choice(CITIES))

    def text(self):
        for x in self.down:
            self.c._carriers[x] = False
        self.c._fails = set()
        self.c._tries = {}
        return self.c._dump()


def _other_docs(rng, names):
    out = []
    for name in names:
        out.append(f"doc {name} 4")
        out.append("node 1 0 root")
        out.append("node 2 1 para")
        out.append(f"node 3 2 span plain {rng.choice(['first try', 'old notes', 'keep me'])}")
    return _lines(out)


def _stdin(coach, pw, club, lift, since, prefix, post, medal, budget, top, addresses):
    rows = [f"coach {coach} {pw}", f"club {club}", f"lift {lift}", f"since {since}", f"prefix {prefix}",
            "post " + " ".join(post), "medal " + " ".join(map(str, medal)), f"budget {budget}", f"winners {top}"]
    rows += [f"address {h} {a}" for h, a in addresses]
    return _lines(rows)


def _earlier(fixtures, stdin, crash):
    """The stores after an earlier run that stopped after `crash` calls on
    all libraries together (or finished, with crash None)."""
    r = Run(fixtures, stdin, crash)
    try:
        r.go()
    except _Crash:
        pass
    c, d, p = r.raw
    head = [x for x in fixtures["liftlog"].splitlines() if x.split()[0] in ("today", "limit", "ttl")]
    p._fails, p._tries = set(), {}
    return {"liftlog": _lines(head) + c._dump(), "docweave": d._dump(), "parcelpost": p._dump()}


def _crash_point(rng, fixtures, stdin):
    """A call count part way through a run: often just after a certificate,
    parcel, label or comment was made, before the certificate records it."""
    r = Run(fixtures, stdin, 10**9)
    r.go()
    if r.marks and rng.random() < 0.6:
        return rng.choice(r.marks)
    return rng.randint(1, max(1, r.spent - 1))


def _place_fails(text, fails):
    """Parcelpost reads fail lines before the accounts; keep its dump order."""
    lines = text.splitlines()
    i = next(i for i, x in enumerate(lines) if x.startswith("account "))
    return _lines(lines[:i] + sorted(fails) + lines[i:])


def _with_faults(fixtures, config=(), posts=(), snags=(), stalls=(), labels=(), account=""):
    fx = dict(fixtures)
    head, body = [], []
    for x in fx["liftlog"].splitlines():
        (head if x.split()[0] in ("today", "limit", "ttl") else body).append(x)
    fx["liftlog"] = _lines(head + list(config) + [f"fault post {n} {k}" for n, k in posts] + body)
    fx["docweave"] += _lines([f"snag {n}" for n in snags] + [f"stall {n}" for n in stalls])
    fx["parcelpost"] = _place_fails(fx["parcelpost"], [f"fail label {account} {n}" for n in labels])
    return fx


def _world(rng, n, big):
    names = sorted(rng.sample(NAMES, n))
    coach = rng.choice(["coach", "trainer", "boss"])
    site = Site(rng, names, coach, (0, 1, 2, 2, 3, 3, 4))
    members = [h for h in names if rng.random() < 0.9]
    site.club("lifters", members, admins=[h for h in members if rng.random() < 0.1])
    if rng.random() < 0.3:
        site.club("other_club", [h for h in names if rng.random() < 0.5])
    for h in names:
        if rng.random() < 0.15:
            site.hide(h, rng.random() < 0.5)
    carriers = sorted(rng.sample(CARRIERS, rng.randint(1, 3)))
    services = {x: rng.sample(SERVICES, rng.randint(1, 2)) for x in carriers}
    countries = sorted(rng.sample(COUNTRIES, rng.randint(2, 4)))
    account = rng.choice(ACCOUNTS)
    with_home = [h for h in names if rng.random() < 0.85]
    depot = Depot(rng, account, rng.randint(1, 4), carriers, services, countries, with_home,
                  down=[x for x in carriers if rng.random() < 0.08],
                  funds=(30, 150) if rng.random() < 0.85 else (2, 6))
    return site, depot, names, members, carriers, services


def hidden(rng):
    cases = []
    for k in range(40):
        big = k >= 34
        site, depot, names, members, carriers, services = _world(rng, rng.randint(4, 10) if not big else
                                                                 rng.randint(30, 40), big)
        carrier = rng.choice(carriers)
        service = rng.choice(services[carrier]) if rng.random() < 0.93 else rng.choice(SERVICES)
        lift = rng.choice([x for x, _ in EXERCISES[:4]])
        since = rng.choice([0, 0, 20, 60, 100])
        prefix = rng.choice(PREFIXES)
        top = rng.randint(1, 5) if not big else rng.randint(8, 14)
        addresses = [(h, a) for h, a in depot.home.items() if rng.random() < 0.95]
        rng.shuffle(addresses)
        for i, (h, a) in enumerate(addresses):
            if rng.random() < 0.06:
                addresses[i] = (h, rng.choice([depot.stray, depot.origin, "A99999", "B7"]))
                addresses.append((h, a))
        medal = [rng.choice([200, 450, 900, 1500, 3200]), rng.randint(5, 40), rng.randint(5, 30), rng.randint(2, 20)]
        if rng.random() < 0.03:
            medal[0] = 0
        budget = rng.choice([400, 800, 1500, 5000, 100000])
        coach, pw, club = site.coach, site.pw[site.coach], "lifters"
        account = depot.account
        r = rng.random()
        if r < 0.03:
            pw += "x"
        elif r < 0.06:
            club = "nobody_club"
        elif r < 0.09:
            lift = "jerk"
        elif r < 0.11:
            prefix = "Bad"
        elif r < 0.13:
            account = "nobody"
        elif r < 0.15:
            prefix = "a_rather_long_prefix"
        stdin = _stdin(coach, pw, club, lift, since, prefix, (account, depot.origin, carrier, service), medal,
                       budget, top, addresses)
        fx = {"liftlog": site.text(), "docweave": _other_docs(rng, rng.sample(["notes", "aw2", "plan"], 2)),
              "parcelpost": depot.text()}
        if rng.random() < 0.6:
            early = stdin.replace(f"prefix {prefix}\n", f"prefix {rng.choice(PREFIXES)}\n")
            if rng.random() < 0.5:
                fx = _earlier(fx, early, None)
            fx = _earlier(fx, stdin, _crash_point(rng, fx, stdin))
        config = []
        if rng.random() < 0.6:
            config.append(f"limit {rng.randint(3, 8)} {rng.randint(6, 12)}")
        if rng.random() < 0.5:
            config.append(f"ttl {rng.randint(4, 12)}")
        density = rng.choice([0.0, 0.15, 0.3, 0.6])
        kinds = rng.choice([["retryable", "lost"], ["lost"], ["retryable", "failed", "lost"]])
        posts = [(n, rng.choice(kinds)) for n in range(1, 3 * top + 4) if rng.random() < density]
        snags = set(rng.sample(range(1, 6 * top + 6), rng.randint(0, top + 1)))
        stalls = set(rng.sample(range(1, 2 * top + 3), rng.randint(0, top)))
        if rng.random() < 0.3:
            n = rng.randint(1, 4 * top)
            snags |= {n, n + 1, n + 2}
        if rng.random() < 0.2:
            n = rng.randint(1, 2 * top)
            stalls |= {n, n + 1, n + 2}
        density = rng.choice([0.0, 0.2, 0.4, 0.7])
        labels = [n for n in range(1, 3 * top + 4) if rng.random() < density]
        fx = _with_faults(fx, config, posts, sorted(snags), sorted(stalls), labels, account)
        cases.append({"stdin": stdin, "fixtures": fx})
    return cases


def _default():
    rng = random.Random("d20-x-awards")
    names = ["ann", "bo", "cy", "dee", "eve", "fay", "gus", "hal", "ivy", "jo"]
    site = Site(rng, names, "coach")
    site.club("lifters", names[:9], admins=["cy"])
    site.club("other_club", ["jo", "ann"])
    site.hide("eve", False)
    site.hide("gus", True)
    depot = Depot(rng, "club", 2, ["arrow", "kite"], {"arrow": ["ground", "rapid"], "kite": ["economy"]},
                  [("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1)], [h for h in names if h != "hal"])
    home = depot.home
    pw = site.pw["coach"]
    post = ("club", depot.origin, "arrow", "ground")
    addresses = [(h, home[h]) for h in names if h in home and h != "fay"] + [("fay", depot.stray)]
    inputs = [
        _stdin("coach", pw, "lifters", "bench", 0, "aw", post, (900, 20, 15, 5), 5000, 5, addresses),
        _stdin("coach", pw, "lifters", "deadlift", 60, "aw", post, (900, 20, 15, 5), 5000, 3, addresses),
        _stdin("coach", pw, "lifters", "press", 0, "may_", ("club", depot.origin, "kite", "economy"),
               (3200, 30, 20, 10), 700, 6, addresses[:6]),
        _stdin("coach", pw, "other_club", "squat", 0, "aw", post, (450, 10, 10, 2), 5000, 2, addresses),
        _stdin("coach", pw + "x", "lifters", "bench", 0, "aw", post, (900, 20, 15, 5), 5000, 5, addresses),
    ]
    fx = {"liftlog": site.text(), "docweave": _other_docs(rng, ["notes", "aw2"]), "parcelpost": depot.text()}
    fx = _earlier(fx, inputs[0].replace("winners 5", "winners 2"), None)
    fx = _earlier(fx, inputs[0], CRASH)
    return _with_faults(fx, ["limit 5 8", "ttl 9"], [(1, "lost"), (3, "retryable"), (4, "retryable"),
                                                    (5, "retryable")],
                        [4, 5], [2], [1, 3, 4], "club"), inputs


CRASH = 39
FIXTURES, INPUTS = _default()


def public():
    return [{"stdin": s, "fixtures": dict(FIXTURES)} for s in INPUTS]
