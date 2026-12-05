import random

from lr.libs import oracle

COUNTRIES = [("AT", 4, 2), ("DE", 5, 1), ("FR", 5, 2), ("IT", 5, 3), ("NL", 4, 1), ("PT", 4, 4), ("SE", 5, 5)]
CITIES = ["berlin", "lyon", "rome", "porto", "malmo", "graz", "utrecht", "bremen", "turin", "nice"]
CARRIERS = ["arrow", "comet", "kite", "pony", "swift"]
SERVICES = ["economy", "rapid", "ground", "priority"]
ACCOUNTS = ["acme", "bolt", "crane", "delta", "ember", "fern_co"]
TRIES = 3
POSTAGE = "postage"


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _postal(rng, digits):
    return "".join(str(rng.randrange(10)) for _ in range(digits))


class Depot:
    """A parcelpost store built by driving the oracle."""

    def __init__(self, rng, accounts, ttl, carriers, services, countries, down=(), funds=(400, 1500)):
        self.rng = rng
        zones = sorted({z for _, _, z in countries})
        span = 1 + zones[-1] - zones[0]
        head = [f"ttl {ttl}", "seq 0"]
        head += [f"country {cc} {d} {z}" for cc, d, z in countries]
        head += [f"carrier {c} up" for c in carriers]
        for c in carriers:
            for s in sorted(services[c]):
                base, per_kg = rng.randint(3, 9) * 50, rng.randint(4, 15) * 10
                for z in range(1, span + 1):
                    if z == 1 or rng.random() < 0.8:
                        head.append(f"rate {c} {s} {z} {base + 75 * (z - 1)} {per_kg + 15 * (z - 1)}")
        self.lib = oracle("parcelpost", _lines(head))
        self.c = c = self.lib.connect()
        self.countries, self.carriers = countries, carriers
        self.accounts = list(accounts)
        self.addresses = {}
        for a in self.accounts:
            c.pp_open_account(a)
            c.pp_deposit(a, rng.randint(*funds) * 100)
            self.addresses[a] = []
            for _ in range(rng.randint(2, 4)):
                cc, d, _ = rng.choice(countries)
                self.addresses[a].append(c.pp_add_address(a, cc, _postal(rng, d), rng.choice(CITIES)))
        self.down = list(down)

    def services(self, carrier):
        return sorted({s for (cx, s, _) in self.c._rates if cx == carrier})

    def text(self, fails=()):
        for x in self.down:
            self.c._carriers[x] = False
        self.c._fails = set(fails)
        self.c._tries = {}
        return self.c._dump()


class Books:
    """A ledger store built by driving the oracle."""

    def __init__(self, carriers, closed=()):
        self.lib = oracle("ledger", "")
        self.c = c = self.lib.connect()
        c.lg_add_currency("USD", 2)
        for name, kind in (("assets", "asset"), ("assets:bank", "asset"), (POSTAGE, "asset"), ("equity", "equity"),
                           ("shipping", "expense")):
            c.lg_open_account(name, kind, "USD")
        for x in carriers:
            c.lg_open_account(f"shipping:{x}", "expense", "USD")
        self.post(20260105, "fund:1", "fund", (POSTAGE, 500000), ("equity", -500000))
        self.closed = list(closed)

    def post(self, date, key, memo, *lines):
        d = self.c.lg_new_draft(memo)
        for a, v in lines:
            self.c.lg_draft_add(d, a, v)
        return self.c.lg_post(d, key, date)

    def text(self, faults=()):
        for name in self.closed:
            bal = self.c.lg_balance(name, self.c.lg_last_seq())
            if bal:
                self.post(20260110, "", "move", (POSTAGE, bal), (name, -bal))
            self.c.lg_close_account(name)
        self.closed = []
        body = "".join(x + "\n" for x in self.c._dump().splitlines() if not x.startswith("attempts "))
        return body + "".join(f"fault {n} {how}\n" for n, how in faults)


def _earlier(d, b, account, oid, src, dst, dims, carrier, service, date, booked=True):
    """What an earlier run did for an order: shipped and, unless it stopped
    in between, booked."""
    c = d.c
    p = c.pp_create_parcel(account, *dims)
    c.pp_set_route(p, src, dst)
    label = c.pp_buy_label(c.pp_get_quote(p, carrier, service))
    price = c.pp_label_price(label)
    if booked:
        b.post(date, f"ship:{oid}", "ship", (f"shipping:{carrier}", price), (POSTAGE, -price))
    return p


def _post(lg, g, draft, key, date):
    for tries in range(1, TRIES + 1):
        try:
            return g.lg_post(draft, key, date)
        except lg.Retryable:
            pass
    try:
        return g.lg_entry_by_key(key)
    except lg.NotFound:
        return None


def _label(pp, c, parcel, carrier, service):
    """Buys a label for the parcel: its id, or raises the failure."""
    quote = c.pp_get_quote(parcel, carrier, service)
    fails = 0
    while True:
        try:
            return c.pp_buy_label(quote)
        except pp.Retryable:
            fails += 1
            if fails == TRIES:
                raise
        except pp.Expired:
            quote = c.pp_get_quote(parcel, carrier, service)


def _void(pp, c, label):
    while True:
        try:
            return c.pp_void_label(label)
        except pp.Retryable:
            pass


def solve(case):
    pp = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = pp.connect()
    lg = oracle("ledger", case["fixtures"]["ledger"])
    g = lg.connect()
    lines = [x.split() for x in case["stdin"].splitlines() if x.strip()]
    account = lines[0][1]
    date = int(lines[1][1])
    out, shipped, cost = [], 0, 0
    for f in lines[2:]:
        oid, src, dst = f[1], f[2], f[3]
        dims = [int(x) for x in f[4:8]]
        carrier, service = f[8], f[9]
        key = f"ship:{oid}"
        try:
            out.append(f"{oid}: booked {g.lg_entry_by_key(key)}")
            continue
        except lg.NotFound:
            pass
        except lg.Error as e:
            out.append(f"{oid}: {e.kind}")
            continue
        try:
            parcel = c.pp_create_parcel(account, *dims)
        except pp.Error as e:
            out.append(f"{oid}: {e.kind}")
            continue
        try:
            c.pp_set_route(parcel, src, dst)
            label = _label(pp, c, parcel, carrier, service)
        except pp.Error as e:
            c.pp_cancel_parcel(parcel)
            out.append(f"{oid}: {e.kind}")
            continue
        price = c.pp_label_price(label)
        draft = g.lg_new_draft("ship")
        try:
            g.lg_draft_add(draft, f"shipping:{carrier}", price)
            g.lg_draft_add(draft, POSTAGE, -price)
            seq = _post(lg, g, draft, key, date)
            why = "retryable"
        except lg.Error as e:
            seq, why = None, e.kind
        if seq is None:
            g.lg_draft_discard(draft)
            _void(pp, c, label)
            c.pp_cancel_parcel(parcel)
            out.append(f"{oid}: voided {why}")
            continue
        out.append(f"{oid}: shipped {parcel} {label} {price} as {seq}")
        shipped += 1
        cost += price
    try:
        balance = c.pp_balance(account)
    except pp.Error as e:
        balance = e.kind
    out.append(f"shipped {shipped} cost {cost} balance {balance}")
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump(), "ledger": g._dump()},
            "calls": {"parcelpost": c._calls, "ledger": g._calls}}


def _default():
    rng = random.Random("c58-x-ship")
    d = Depot(rng, ["crane"], ttl=2, carriers=["arrow", "comet", "kite", "swift"],
              services={"arrow": ["rapid", "ground"], "comet": ["ground"], "kite": ["economy", "ground"],
                        "swift": ["rapid", "priority"]},
              countries=[("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1)], down=["comet"])
    b = Books(["arrow", "comet", "kite"], closed=["shipping:kite"])
    a = d.addresses["crane"]
    _earlier(d, b, "crane", "o1", a[0], a[1], (1200, 30, 20, 10), "arrow", "ground", 20260301)
    _earlier(d, b, "crane", "o2", a[1], a[0], (800, 10, 10, 10), "swift", "rapid", 20260301, booked=False)
    return d, b


DEPOT, BOOKS = _default()
ADDR = DEPOT.addresses["crane"]
FIXTURES = {
    "parcelpost": DEPOT.text(fails=[("label", "crane", n) for n in (2, 3, 6, 7, 8)] + [("void", "crane", 1)]),
    "ledger": BOOKS.text([(2, "fail"), (3, "lost"), (5, "fail"), (6, "fail"), (7, "fail")]),
}


def _case(stdin, fixtures=None):
    return {"stdin": stdin, "fixtures": dict(fixtures or FIXTURES)}


def _order(oid, src, dst, dims, carrier, service):
    return f"ship {oid} {src} {dst} {' '.join(str(x) for x in dims)} {carrier} {service}"


def public():
    a, b, c = ADDR[0], ADDR[1], ADDR[-1]
    head = ["account crane", "date 20260315"]
    return [
        _case(_lines(head + [_order("o1", a, b, (1200, 30, 20, 10), "arrow", "ground"),
                             _order("o3", a, b, (2500, 40, 30, 20), "arrow", "ground"),
                             _order("o4", b, c, (900, 20, 20, 20), "arrow", "rapid"),
                             _order("o5", a, b, (700, 10, 10, 10), "swift", "rapid"),
                             _order("o3", a, b, (2500, 40, 30, 20), "arrow", "ground")])),
        _case(_lines(head + [_order("o6", a, b, (500, 10, 10, 10), "kite", "ground"),
                             _order("o7", a, b, (500, 10, 10, 10), "comet", "ground"),
                             _order("o8", a, a, (500, 10, 10, 10), "arrow", "ground"),
                             _order("o9", a, b, (70001, 10, 10, 10), "arrow", "ground"),
                             _order("o10", a, "A999", (500, 10, 10, 10), "arrow", "ground"),
                             _order("o11", a, b, (500, 10, 10, 10), "arrow", "teleport"),
                             _order("O12", a, b, (500, 10, 10, 10), "arrow", "ground")])),
        _case(_lines(["account crane", "date 20260401"]
                     + [_order(f"b{i}", a, b, (300 + 100 * i, 10, 10, 10), "arrow", "ground") for i in range(5)])),
        _case(_lines(["account bolt", "date 20260315", _order("o1", a, b, (500, 10, 10, 10), "arrow", "ground"),
                      _order("z1", a, b, (500, 10, 10, 10), "arrow", "ground")])),
        _case(_lines(head + [_order("p1", a, b, (500, 10, 10, 10), "pony", "ground"),
                             _order("p2", a, b, (30000, 100, 100, 100), "swift", "priority"),
                             _order("o2", a, b, (500, 10, 10, 10), "swift", "rapid")])),
    ]


def hidden(rng):
    cases = []
    for n in range(45):
        carriers = sorted(rng.sample(CARRIERS, rng.randint(2, 4)))
        services = {x: rng.sample(SERVICES, rng.randint(1, 3)) for x in carriers}
        countries = sorted(rng.sample(COUNTRIES, rng.randint(2, 5)))
        account = rng.choice(ACCOUNTS)
        down = [x for x in carriers if rng.random() < 0.1]
        d = Depot(rng, [account], ttl=rng.randint(1, 4), carriers=carriers, services=services, countries=countries,
                  down=down, funds=(400, 1500) if rng.random() < 0.9 else (3, 15))
        booked = [x for x in carriers if rng.random() < 0.85]
        closed = [x for x in booked if rng.random() < 0.1]
        b = Books(booked, closed=[f"shipping:{x}" for x in closed])
        addrs = d.addresses[account]
        date = rng.choice([20260315, 20260402, 20260228])
        if rng.random() < 0.05:
            b.c.lg_close_period(date // 100)
        orders, k = [], 0
        count = rng.randint(2, 10 if n < 38 else 40)
        for i in range(count):
            oid = f"o{i}"
            src, dst = rng.sample(addrs, 2)
            r = rng.random()
            if r < 0.04:
                dst = src
            elif r < 0.07:
                dst = rng.choice(["A9999", "B1", "P2"])
            dims = (rng.choice([rng.randint(100, 3000), rng.randint(3000, 30000)]), rng.randint(5, 80),
                    rng.randint(5, 60), rng.randint(2, 50))
            if rng.random() < 0.02:
                dims = (70001,) + dims[1:]
            x = rng.choice(carriers)
            service = rng.choice(d.services(x)) if rng.random() < 0.95 else rng.choice(SERVICES)
            if rng.random() < 0.02:
                x = rng.choice(["zeppelin", "Arrow"])
            if r > 0.98:
                oid = rng.choice(["Ord9", "o" + "9" * 40])
            orders.append((oid, src, dst, dims, x, service))
        for oid, src, dst, dims, x, service in orders:
            if rng.random() < 0.25 and oid.startswith("o") and len(oid) < 10 and src != dst \
                    and dst.startswith("A") and dims[0] <= 70000 and x in carriers and x not in down \
                    and x in booked and x not in closed and (x, service) in {(y, s) for (y, s, _) in d.c._rates}:
                try:
                    _earlier(d, b, account, oid, src, dst, dims, x, service, 20260301, booked=rng.random() < 0.85)
                except (d.lib.Error, b.lib.Error):
                    pass
        rows = [_order(*o) for o in orders]
        for _ in range(rng.randint(0, 3)):
            rows.insert(rng.randint(0, len(rows)), rng.choice(rows))
        if rng.random() < 0.05:
            account = rng.choice([a for a in ACCOUNTS if a != account])
        fails = []
        for op, most in (("label", 3 * len(rows) + 5), ("void", len(rows) + 3)):
            k = 1
            while k < most:
                if rng.random() < 0.3:
                    run = rng.choice([1, 1, 2, 3, 3])
                    fails += [(op, d.accounts[0], k + i) for i in range(run)]
                    k += run
                k += 1
        attempts = 3 * len(rows) + 3
        density = rng.choice([0.0, 0.1, 0.3, 0.5, 0.8])
        kinds = rng.choice([["fail", "lost"], ["fail", "fail", "fail", "lost"], ["lost"]])
        faults = [(k, rng.choice(kinds)) for k in range(1, attempts + 1) if rng.random() < density]
        cases.append(_case(_lines([f"account {account}", f"date {date}"] + rows),
                           {"parcelpost": d.text(fails), "ledger": b.text(faults)}))
    return cases
