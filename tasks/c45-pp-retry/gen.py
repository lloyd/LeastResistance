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
    return World(random.Random("parcelpost-c45"), accounts=2, ttl=1, down=["comet"],
                 targets=["created"] * 7 + ["noroute", "labeled"],
                 countries=[("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1)], carriers=["atlas", "comet", "kite", "swift"],
                 services={"atlas": ["express", "ground"], "comet": ["ground"], "kite": ["economy", "ground"],
                           "swift": ["express", "priority"]})


DEFAULT = _default()
FIXTURE = DEFAULT.text(fails=[("label", DEFAULT.accounts[0], n) for n in (2, 3, 4, 5, 9)]
                       + [("label", DEFAULT.accounts[1], n) for n in (1, 3)])


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        out.append(f"{f[0]} {_buy(lib, c, f[0], f[1], f[2:])}")
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _buy(lib, c, p, service, carriers):
    for x in carriers:
        try:
            q = c.pp_get_quote(p, x, service)
        except (lib.Unavailable, lib.NotFound, lib.Invalid):
            continue
        except lib.Conflict:
            return "not ready"
        attempts = 0
        while attempts < 3:
            try:
                label = c.pp_buy_label(q)
                return f"{c.pp_label_tracking(label)} {c.pp_label_price(label)}"
            except lib.Retryable:
                attempts += 1
            except lib.Expired:
                q = c.pp_get_quote(p, x, service)
            except lib.Insufficient:
                return "insufficient funds"
    return "failed"


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _services(c, x):
    return sorted({s for (cx, s, _) in c._rates if cx == x})


def _line(rng, w, p):
    c = w.c
    x = rng.choice(w.carriers)
    service = rng.choice(_services(c, x)) if rng.random() < 0.85 else rng.choice(SERVICES)
    others = [y for y in w.carriers if y != x]
    rng.shuffle(others)
    carriers = [x] + others[:rng.randint(0, len(others))]
    if rng.random() < 0.1:
        carriers.insert(rng.randrange(len(carriers) + 1), rng.choice(["zeppelin", "Atlas"]))
    return f"{p} {service} {' '.join(carriers)}"


def public():
    w, p = DEFAULT, DEFAULT.parcels
    owner = [w.c._parcels[int(x[1:])]["account"] for x in p]
    a = [x for x, o in zip(p, owner) if o == w.accounts[0]]
    b = [x for x, o in zip(p, owner) if o == w.accounts[1]]
    return [
        _case(_lines([f"{a[0]} ground atlas kite", f"{a[1]} ground atlas kite", f"{a[2]} express kite swift"])),
        _case(_lines([f"{b[0]} ground comet atlas", f"{p[7]} ground atlas", f"{p[8]} ground atlas",
                      f"{b[1]} priority atlas zeppelin swift"])),
        _case(_lines([f"{a[0]} economy swift", f"{a[0]} economy swift", f"{b[0]} teleport atlas kite swift"])),
        _case(_lines([f"{x} ground atlas kite swift comet" for x in p])),
        _case(_lines([f"{x} express swift atlas" for x in reversed(p)])),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        kinds = ["created", "noroute", "labeled", "in_transit"]
        targets = rng.choices(kinds, [12, 1, 1, 1], k=rng.randint(2, 10 if n < 40 else 40))
        w = World(rng, accounts=rng.randint(1, 3), targets=targets, ttl=rng.randint(1, 3), rich=rng.random() < 0.8)
        fails = []
        for a in w.accounts:
            k = 1
            while k < 3 * len(targets) + 5:
                if rng.random() < 0.35:
                    run = rng.choice([1, 1, 2, 3, 3])
                    fails += [("label", a, k + i) for i in range(run)]
                    k += run
                k += 1
        order = w.parcels[:]
        rng.shuffle(order)
        order = [p if rng.random() < 0.85 else rng.choice(w.parcels) for p in order]
        lines = [_line(rng, w, p) for p in order]
        cases.append(_case(_lines(lines), w.text(fails)))
    return cases
