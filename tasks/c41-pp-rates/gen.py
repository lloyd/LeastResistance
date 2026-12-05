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
                 countries=None, carriers=None):
        self.rng = rng
        countries = sorted(countries or rng.sample(COUNTRIES, rng.randint(3, len(COUNTRIES))))
        carriers = sorted(carriers or rng.sample(CARRIERS, rng.randint(2, 4)))
        zones = sorted({z for _, _, z in countries})
        span = 1 + zones[-1] - zones[0]
        head = [f"ttl {ttl if ttl is not None else rng.randint(2, 5)}", "seq 0"]
        head += [f"country {cc} {d} {z}" for cc, d, z in countries]
        head += [f"carrier {c} up" for c in carriers]
        for c in carriers:
            for s in sorted(rng.sample(SERVICES, rng.randint(1, 3))):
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
    return World(random.Random("parcelpost-c41"), accounts=2, down=["pony"],
                 targets=["created", "created", "noroute", "labeled", "created", "delivered", "created", "cancelled",
                          "created"])


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    offers = []
    for x in c.pp_list_carriers():
        if c.pp_carrier_up(x):
            offers += [(x, s) for s in c.pp_list_services(x)]
    out = []
    for line in case["stdin"].splitlines():
        p = line.strip()
        if not p:
            continue
        try:
            status = c.pp_parcel_status(p)
        except lib.Invalid:
            out.append(f"{p} invalid")
            continue
        except lib.NotFound:
            out.append(f"{p} unknown")
            continue
        if status != "created":
            out.append(f"{p} {status}")
            continue
        quotes, routed = [], True
        for x, s in offers:
            try:
                q = c.pp_get_quote(p, x, s)
            except lib.NotFound:
                continue
            except lib.Conflict:
                routed = False
                break
            quotes.append((c.pp_quote_price(q), x, s))
        if not routed:
            out.append(f"{p} no route")
            continue
        quotes.sort()
        out.append(f"{p} {len(quotes)} quotes")
        out.extend(f"  {x} {s} {price}" for price, x, s in quotes)
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def public():
    p = DEFAULT.parcels
    return [
        _case(_lines([p[0], p[2], p[3]])),
        _case(_lines([p[1], "P999", "p7", p[5]])),
        _case(_lines([p[4], "L" + p[6][1:], p[7]])),
        _case(_lines(p)),
        _case(_lines([p[8], p[0], p[8], "P0", "P01"])),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        w = World(rng, accounts=rng.randint(1, 3), parcels=rng.randint(2, 12 if n < 30 else 40))
        lines = []
        for _ in range(rng.randint(1, 12 if n < 30 else 60)):
            r = rng.random()
            if r < 0.8:
                lines.append(rng.choice(w.parcels))
            else:
                p = rng.choice(w.parcels)
                lines.append(rng.choice(["P" + str(int(p[1:]) + 500), p.lower(), "A" + p[1:], "P0" + p[1:], "P",
                                         "P-1"]))
        cases.append(_case(_lines(lines), w.text()))
    return cases
