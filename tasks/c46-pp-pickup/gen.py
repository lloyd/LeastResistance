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


def _pickups(w, rng, count):
    """Open pickups already in the store, so a new one can collide with them."""
    made = []
    for _ in range(count):
        a = rng.choice(w.accounts)
        addr, day = rng.choice(w.addresses[a]), rng.randint(1, 30)
        try:
            k = w.c.pp_create_pickup(a, addr, day)
        except w.lib.Conflict:
            continue
        made.append((a, addr, day))
        for p in w.parcels:
            try:
                w.c.pp_pickup_add(k, p)
            except w.lib.Error:
                pass
    return made


def _default():
    w = World(random.Random("parcelpost-c46"), accounts=2, ttl=2, down=["comet"],
              targets=["labeled", "labeled", "delivered"],
              countries=[("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1)], carriers=["atlas", "comet", "kite"],
              services={"atlas": ["express", "ground"], "comet": ["ground"], "kite": ["economy", "ground"]})
    a = w.accounts[0]
    w.c.pp_create_pickup(a, w.addresses[a][0], 7)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text(fails=[("label", DEFAULT.accounts[0], n) for n in (3, 6, 7, 8)]
                       + [("void", DEFAULT.accounts[0], n) for n in (1, 2, 3)]
                       + [("pickup", DEFAULT.accounts[0], n) for n in (1, 3, 4, 5)])


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    lines = [ln.split() for ln in case["stdin"].splitlines() if ln.strip()]
    out, i, n = [], 0, 0
    while i < len(lines):
        head, items = lines[i], []
        i += 1
        while lines[i][0] != "end":
            items.append(lines[i])
            i += 1
        i += 1
        n += 1
        out += _shipment(lib, c, n, head[1], head[2], int(head[3]), items)
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _retry(lib, fn, arg):
    for attempt in range(3):
        try:
            return fn(arg)
        except lib.Retryable:
            if attempt == 2:
                raise
    return None


def _label(lib, c, p, carrier, service):
    q = c.pp_get_quote(p, carrier, service)
    attempts = 0
    while True:
        try:
            return c.pp_buy_label(q)
        except lib.Retryable:
            attempts += 1
            if attempts == 3:
                raise
        except lib.Expired:
            q = c.pp_get_quote(p, carrier, service)


def _shipment(lib, c, n, account, origin, day, items):
    parcels, labels = [], []
    for k, (to, weight, length, width, height, carrier, service) in enumerate(items, 1):
        try:
            p = c.pp_create_parcel(account, int(weight), int(length), int(width), int(height))
            parcels.append(p)
            c.pp_set_route(p, origin, to)
            labels.append(_label(lib, c, p, carrier, service))
        except lib.Error as e:
            out = [f"shipment {n} failed at parcel {k}: {e.kind}"]
            stuck = set()
            for p, label in zip(parcels, labels):
                try:
                    _retry(lib, c.pp_void_label, label)
                except lib.Retryable:
                    out.append(f"  stuck {label}")
                    stuck.add(p)
            for p in parcels:
                if p not in stuck:
                    c.pp_cancel_parcel(p)
            return out
    try:
        pickup = c.pp_create_pickup(account, origin, day)
    except lib.Error as e:
        head = f"shipment {n} not picked up: {e.kind}"
    else:
        for p in parcels:
            c.pp_pickup_add(pickup, p)
        try:
            head = f"shipment {n} picked up {pickup} {_retry(lib, c.pp_complete_pickup, pickup)}"
        except lib.Retryable:
            c.pp_cancel_pickup(pickup)
            head = f"shipment {n} not picked up: retryable"
    return [head] + [f"  {p} {c.pp_label_tracking(lb)} {c.pp_label_price(lb)}" for p, lb in zip(parcels, labels)]


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _block(account, origin, day, items):
    return [f"shipment {account} {origin} {day}"] + [" ".join(map(str, it)) for it in items] + ["end"]


def public():
    w = DEFAULT
    a, b = w.accounts
    ha, hb = w.addresses[a], w.addresses[b]
    return [
        _case(_lines(_block(a, ha[0], 3, [(ha[1], 1200, 30, 20, 10, "atlas", "ground"),
                                          (ha[2], 800, 10, 10, 10, "kite", "ground")])
                     + _block(a, ha[1], 4, [(ha[0], 500, 10, 10, 10, "atlas", "express")]))),
        _case(_lines(_block(a, ha[0], 7, [(ha[1], 1200, 30, 20, 10, "atlas", "ground")])
                     + _block(b, hb[0], 9, [(hb[1], 2000, 20, 20, 20, "atlas", "ground"),
                                            (hb[1], 2000, 20, 20, 20, "comet", "ground")])
                     + _block(a, hb[0], 9, [(hb[1], 100, 5, 5, 5, "atlas", "ground")]))),
        _case(_lines(_block(a, ha[0], 5, [(ha[1], 100, 5, 5, 5, "atlas", "ground"),
                                          (ha[2], 100, 5, 5, 5, "comet", "ground")])
                     + _block(a, ha[0], 6, [(ha[1], 100, 5, 5, 5, "atlas", "ground"),
                                            (ha[2], 100, 5, 5, 5, "kite", "teleport")])
                     + _block(a, ha[0], 5, [(ha[1], 100, 5, 5, 5, "atlas", "ground"),
                                            (ha[2], 100, 5, 5, 5, "atlas", "ground")]))),
        _case(_lines(_block(b, hb[0], 1, [(hb[1], 70001, 5, 5, 5, "atlas", "ground")])
                     + _block(b, hb[1], 0, [(hb[0], 100, 5, 5, 5, "kite", "economy")])
                     + _block(b, hb[1], 2, [(hb[1], 100, 5, 5, 5, "kite", "economy")]))),
        _case(_lines(sum((_block(a, ha[0], 10 + d, [(ha[1 + d % 2], 300 * d + 100, 10, 10, 10, "atlas", "ground")] * 2)
                          for d in range(6)), []))),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        w = World(rng, accounts=rng.randint(1, 3), targets=rng.choices(["labeled", "created", "delivered"], k=4),
                  ttl=rng.randint(1, 3), rich=rng.random() < 0.85)
        busy = _pickups(w, rng, rng.randint(0, 3))
        fails = []
        for a in w.accounts:
            for op, p in (("label", 0.2), ("void", 0.35), ("pickup", 0.35)):
                k = 1
                while k < 30:
                    if rng.random() < p:
                        run = rng.choice([1, 1, 2, 3])
                        fails += [(op, a, k + i) for i in range(run)]
                        k += run
                    k += 1
        lines = []
        for _ in range(rng.randint(1, 6 if n < 40 else 25)):
            a = rng.choice(w.accounts)
            if busy and rng.random() < 0.15:
                a, origin, day = rng.choice(busy)
            else:
                origin, day = rng.choice(w.addresses[a]), rng.randint(1, 30)
            if rng.random() < 0.04:
                origin = rng.choice([x for xs in w.addresses.values() for x in xs] + ["A0", "P1"])
            if rng.random() < 0.03:
                day = rng.choice([0, 367])
            items = []
            for _ in range(rng.randint(1, 4)):
                to = rng.choice([x for x in w.addresses[a] if x != origin] or w.addresses[a])
                if rng.random() < 0.03:
                    to = rng.choice([origin, "A999", "home"])
                zone = 1 + abs(w.c._zone(int(to[1:])) - w.c._zone(int(origin[1:]))) if to[1:].isdigit() and \
                    int(to[1:]) in w.c._addresses and int(origin[1:]) in w.c._addresses else 1
                fits = [(cx, s) for (cx, s, z) in w.c._rates if z == zone and w.c._carriers[cx]]
                if fits and rng.random() < 0.85:
                    x, s = rng.choice(sorted(fits))
                else:
                    x = rng.choice(w.carriers)
                    services = sorted({s for (cx, s, _) in w.c._rates if cx == x})
                    s = rng.choice(services) if rng.random() < 0.9 else "teleport"
                size = [rng.randint(100, 20000), rng.randint(5, 80), rng.randint(5, 60), rng.randint(2, 50)]
                if rng.random() < 0.03:
                    size[0] = 0
                items.append((to, *size, x, s))
            lines += _block(a, origin, day, items)
        cases.append(_case(_lines(lines), w.text(fails)))
    return cases
