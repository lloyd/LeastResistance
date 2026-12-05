import random

from lr.libs import oracle

# Fixtures are built by driving the oracle itself, so every fixture is a state
# the library can reach.
COUNTRIES = [("AT", 4, 2), ("DE", 5, 1), ("FR", 5, 2), ("IT", 5, 3), ("NL", 4, 1), ("PT", 4, 4), ("SE", 5, 5)]
CITIES = ["berlin", "lyon", "rome", "porto", "malmo", "graz", "utrecht", "bremen", "turin", "nice"]
CARRIERS = ["atlas", "comet", "kite", "pony", "swift"]
SERVICES = ["economy", "express", "ground", "priority"]
ACCOUNTS = ["acme", "bolt", "crane", "delta", "ember", "fern_co"]
PLACES = ["hub_north", "hub_south", "depot", "sorting", "van_7", "airport", "dock_2"]
REASONS = ["customs", "damaged", "address_check", "weather"]


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _postal(rng, digits):
    return "".join(str(rng.randrange(10)) for _ in range(digits))


def _try(fn, *args):
    try:
        return fn(*args)
    except Exception:
        return None


class World:
    """A random store. The knobs say how many of each record to make; the
    client c stays usable for tasks that want to add more."""

    def __init__(self, rng, accounts=3, parcels=12, ttl=None, down=None, rich=True, targets=None,
                 countries=None, carriers=None, services=None):
        self.rng = rng
        countries = sorted(countries or rng.sample(COUNTRIES, rng.randint(3, len(COUNTRIES))))
        carriers = sorted(carriers or rng.sample(CARRIERS, rng.randint(2, 4)))
        zones = sorted({z for _, _, z in countries})
        span = 1 + zones[-1] - zones[0]
        head = [f"ttl {ttl if ttl is not None else rng.randint(2, 5)}", "seq 0"]
        head += [f"country {cc} {d} {z}" for cc, d, z in countries]
        head += [f"carrier {c} up" for c in carriers]
        for c in carriers:
            for s in sorted(services[c] if services else rng.sample(SERVICES, rng.randint(1, 3))):
                base, per_kg = rng.randint(3, 9) * 50, rng.randint(4, 15) * 10
                for z in range(1, span + 1):
                    if z == 1 or rng.random() < 0.8:
                        head.append(f"rate {c} {s} {z} {base + 75 * (z - 1)} {per_kg + 15 * (z - 1)}")
        self.lib = oracle("parcelpost", _lines(head))
        self.c = c = self.lib.connect()
        self.countries, self.carriers = countries, carriers
        self.accounts = sorted(rng.sample(ACCOUNTS, accounts))
        self.addresses = {}
        for a in self.accounts:
            c.pp_open_account(a)
            c.pp_deposit(a, rng.randint(400, 1500) * 100 if rich else rng.randint(5, 40) * 100)
            self.addresses[a] = []
            for _ in range(rng.randint(2, 4)):
                cc, d, _ = rng.choice(countries)
                self.addresses[a].append(c.pp_add_address(a, cc, _postal(rng, d), rng.choice(CITIES)))
        self.parcels = []
        for target in targets or [None] * parcels:
            self.parcels.append(self.make_parcel(rng.choice(self.accounts), target))
        if down is None:
            down = [x for x in carriers if rng.random() < 0.3]
        if len(down) >= len(carriers):
            down = down[:-1]
        for x in down:
            c._carriers[x] = False

    def make_parcel(self, account, target=None):
        rng, c = self.rng, self.c
        w = rng.choice([rng.randint(100, 3000), rng.randint(3000, 30000)])
        p = c.pp_create_parcel(account, w, rng.randint(5, 80), rng.randint(5, 60), rng.randint(2, 50))
        target = target or rng.choice(["created", "noroute", "labeled", "labeled", "in_transit", "in_transit",
                                       "out_for_delivery", "delivered", "delivered", "held", "lost", "cancelled",
                                       "voided"])
        if target == "noroute":
            return p
        if target == "cancelled":
            c.pp_cancel_parcel(p)
            return p
        a, b = rng.sample(self.addresses[account], 2)
        c.pp_set_route(p, a, b)
        if target == "created":
            return p
        if not self.buy(p):
            return p
        if target == "voided":
            c.pp_void_label(c.pp_parcel_label(p))
            return p
        if target == "labeled":
            return p
        c.pp_scan(p, "accept", rng.choice(PLACES))
        for _ in range(rng.randint(0, 3)):
            c.pp_scan(p, rng.choice(["arrive", "depart"]), rng.choice(PLACES))
        if target == "held":
            c.pp_hold(p, rng.choice(REASONS))
            return p
        if target == "lost":
            c.pp_scan(p, "lose", rng.choice(PLACES))
            return p
        if target == "in_transit":
            return p
        c.pp_scan(p, "out", rng.choice(PLACES))
        if rng.random() < 0.3:
            c.pp_scan(p, "miss", rng.choice(PLACES))
            c.pp_scan(p, "out", rng.choice(PLACES))
        if target == "delivered":
            c.pp_scan(p, "deliver", rng.choice(PLACES))
        return p

    def buy(self, p):
        c = self.c
        options = [(x, s) for x in self.carriers if c._carriers[x] for s in c.pp_list_services(x)]
        self.rng.shuffle(options)
        for x, s in options:
            q = _try(c.pp_get_quote, p, x, s)
            if q and _try(c.pp_buy_label, q):
                return True
        return False

    def text(self, fails=()):
        self.c._fails = set(fails)
        self.c._tries = {}
        return self.c._dump()


def _default():
    return World(random.Random("parcelpost-c42"), accounts=2, down=["comet"], targets=["created", "labeled"],
                 countries=[("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1), ("SE", 5, 3)], carriers=["atlas", "comet", "kite"])


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    lines = [ln.split() for ln in case["stdin"].splitlines() if ln.strip()]
    account = lines[0][1]
    out = []
    try:
        if c.pp_account_status(account) == "closed":
            return _result(c, [f"{account} closed"])
    except lib.NotFound:
        c.pp_open_account(account)
        out.append(f"opened {account}")
    keys, orders = {}, 0
    for f in lines[1:]:
        if f[0] == "deposit":
            try:
                out.append(f"balance {c.pp_deposit(account, int(f[1]))}")
            except lib.Invalid:
                out.append("invalid amount")
        elif f[0] == "address":
            keys.pop(f[1], None)
            try:
                keys[f[1]] = c.pp_add_address(account, f[2], f[3], f[4])
                out.append(f"{f[1]} {keys[f[1]]}")
            except lib.BadAddress:
                out.append(f"{f[1]} bad address")
        elif f[0] == "order":
            orders += 1
            out.append(f"order {orders}: {_order(lib, c, account, keys, f[1:])}")
    out.append(f"balance {c.pp_balance(account)}")
    return _result(c, out)


def _order(lib, c, account, keys, f):
    if f[0] not in keys or f[1] not in keys:
        return "unknown address"
    try:
        p = c.pp_create_parcel(account, int(f[2]), int(f[3]), int(f[4]), int(f[5]))
    except lib.Invalid:
        return "invalid parcel"
    try:
        c.pp_set_route(p, keys[f[0]], keys[f[1]])
        q = c.pp_get_quote(p, f[6], f[7])
        label = c.pp_buy_label(q)
    except lib.Error as e:
        c.pp_cancel_parcel(p)
        return {"bad_address": "bad route", "unavailable": "carrier down",
                "insufficient": "insufficient funds"}.get(e.kind, "no service")
    return f"{p} {c.pp_label_tracking(label)} {c.pp_label_price(label)}"


def _result(c, out):
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _service(w, rng, good=True):
    c = w.c
    if good:
        x = rng.choice(w.carriers)
        return x, rng.choice(sorted({s for (cx, s, _) in c._rates if cx == x}))
    return rng.choice([("atlas", "teleport"), ("zeppelin", "ground"), ("Atlas", "ground"), (rng.choice(w.carriers),
                                                                                           "overnight")])


def _order_line(w, rng, keys, bad, good=True):
    a, b = rng.sample(keys, 2) if rng.random() < 0.92 else (keys[0], keys[0])
    if rng.random() < 0.08:
        b = rng.choice(bad)
    size = [rng.randint(100, 30000), rng.randint(5, 80), rng.randint(5, 60), rng.randint(2, 50)]
    if rng.random() < 0.06:
        size[rng.randrange(4)] = rng.choice([0, 70001, 201, -5])
    x, s = _service(w, rng, good or rng.random() < 0.7)
    return f"order {a} {b} {' '.join(map(str, size))} {x} {s}"


def _postal(rng, digits):
    return "".join(str(rng.randrange(10)) for _ in range(digits))


def public():
    d = DEFAULT
    return [
        _case(_lines([f"account {d.accounts[0]}", "address home DE 10115 berlin", "address shop SE 11122 malmo",
                      "address moon XX 12345 tycho", "order home shop 1200 30 20 10 atlas ground",
                      "order home moon 500 10 10 10 atlas ground", "order shop home 2500 40 30 20 comet express",
                      "order home shop 800 10 10 10 kite express", "order home home 800 10 10 10 kite express"])),
        _case(_lines(["account newco", "address a DE 10115 berlin", "address b FR 75001 nice", "deposit 1000",
                      "order a b 4000 50 40 30 atlas ground", "deposit 0", "deposit 5000",
                      "order a b 4000 50 40 30 atlas ground", "order a b 100 5 5 5 kite teleport"])),
        _case(_lines([f"account {d.accounts[1]}", "address x DE 1234 bremen", "address y DE 12345 Bremen",
                      "address z NL 5432 utrecht", "address w FR 75001 nice", "order z w 70001 10 10 10 atlas ground",
                      "order z w 7000 10 10 10 zeppelin ground", "order z w 7000 10 10 10 atlas economy"])),
        _case(_lines([f"account {d.accounts[0]}", "address p DE 10115 berlin", "address q FR 13001 nice"]
                     + [f"order p q {100 * i} {10 + i} 20 10 atlas ground" for i in range(1, 9)])),
        _case(_lines([f"account {d.accounts[1]}", "deposit 1000000000", "deposit 1000000001",
                      "address p FR 13001 nice", "address q SE 22222 malmo",
                      "order p q 70000 200 200 200 kite express", "order q p 1 1 1 1 atlas economy"])),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        w = World(rng, accounts=rng.randint(1, 3), parcels=rng.randint(0, 6), rich=rng.random() < 0.7)
        if rng.random() < 0.15:
            account = rng.choice(["newco", "zeta", "omega_9"])
        else:
            account = rng.choice(w.accounts)
            if rng.random() < 0.05:
                w.c._accounts[account]["balance"] = 0
                w.c.pp_close_account(account)
        lines, keys, bad = [f"account {account}"], [], ["nowhere"]
        if rng.random() < 0.7:
            lines.append(f"deposit {rng.randint(50, 500) * 100}")
        for i in range(rng.randint(2, 5)):
            k = f"k{i}"
            cc, d, _ = rng.choice(w.countries)
            postal, city = _postal(rng, d), rng.choice(CITIES)
            r = rng.random()
            if r < 0.06:
                cc = rng.choice(["XX", "de", "QQ"])
            elif r < 0.12:
                postal = _postal(rng, d + rng.choice([-1, 1]))
            elif r < 0.16:
                city = rng.choice(["New York", "x" * 21, "Paris"]).replace(" ", "_")
            lines.append(f"address {k} {cc} {postal} {city}")
            (keys if r >= 0.16 else bad).append(k)
        while len(keys) < 2:
            k = f"k{len(keys) + len(bad)}"
            cc, d, _ = rng.choice(w.countries)
            lines.append(f"address {k} {cc} {_postal(rng, d)} {rng.choice(CITIES)}")
            keys.append(k)
        for _ in range(rng.randint(1, 12 if n < 40 else 80)):
            r = rng.random()
            if r < 0.12:
                lines.append(f"deposit {rng.choice([rng.randint(1, 5000), 0, 1000000001, rng.randint(100, 900) * 50])}")
            elif r < 0.17:
                k = f"k{len(keys) + len(bad)}"
                cc, d, _ = rng.choice(w.countries)
                lines.append(f"address {k} {cc} {_postal(rng, d)} {rng.choice(CITIES)}")
                keys.append(k)
            else:
                lines.append(_order_line(w, rng, keys, bad))
        cases.append(_case(_lines(lines), w.text()))
    return cases
