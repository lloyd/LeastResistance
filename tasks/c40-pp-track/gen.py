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
    w = World(random.Random("parcelpost-c40"), accounts=2, down=[],
              targets=["labeled", "in_transit", "delivered", "held", "voided", "out_for_delivery", "lost",
                       "created", "in_transit", "delivered"])
    p = w.parcels[1]
    for i in range(23 - w.c.pp_event_count(p)):
        w.c.pp_scan(p, ["arrive", "depart"][i % 2], PLACES[i % len(PLACES)])
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        t = line.strip()
        if not t:
            continue
        try:
            p = c.pp_find_tracking(t)
        except lib.Invalid:
            out.append(f"{t} invalid")
            continue
        except lib.NotFound:
            out.append(f"{t} unknown")
            continue
        status = c.pp_parcel_status(p)
        head = f"{t} {p} {status}"
        if status == "held":
            head += " " + c.pp_hold_reason(p)
        events = []
        while True:
            page = c.pp_history(p, len(events), 20)
            events += page
            if len(page) < 20:
                break
        out.append(head)
        out.extend(f"  {i} {code} {place}" for i, (code, place) in enumerate(events, 1))
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _trackings(w):
    c, active, void = w.c, [], []
    for n in sorted(c._labels):
        t = f"{c._labels[n]['carrier'].upper()}{n:06d}"
        (active if c._labels[n]["status"] == "active" else void).append(t)
    return active, void


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _pub():
    active, void = _trackings(DEFAULT)
    return active, void


def public():
    active, void = _pub()
    return [
        _case(_lines([active[0], active[1], "atlas000004"])),
        _case(_lines([void[0], active[2], active[3], "ZZZ999999"])),
        _case(_lines([active[4], "ATLAS4", active[5]])),
        _case(_lines(active + void)),
        _case(_lines([active[0], active[0], "A0000001", "ABCDEFGHIJKLMNOPQ000001"])),
    ]


def _noise(rng, active):
    t = rng.choice(active) if active else "ATLAS000001"
    letters = t.rstrip("0123456789")
    digits = t[len(letters):]
    return rng.choice([t.lower(), letters + digits[-2:], letters + "0" + digits, "X" + digits,
                       letters + str(rng.randint(100, 999)).zfill(6), letters, digits, "Q" * 17 + "000001"])


def hidden(rng):
    cases = []
    for n in range(40):
        w = World(rng, accounts=rng.randint(1, 4), parcels=rng.randint(3, 25 if n < 30 else 60))
        for p in w.parcels:
            if w.c.pp_parcel_status(p) == "in_transit" and rng.random() < 0.5:
                extra = rng.choice([rng.randint(1, 60), 20 - w.c.pp_event_count(p), 40 - w.c.pp_event_count(p)])
                for i in range(max(0, extra)):
                    w.c.pp_scan(p, rng.choice(["arrive", "depart"]), rng.choice(PLACES))
        active, void = _trackings(w)
        lines = []
        for _ in range(rng.randint(1, 30)):
            r = rng.random()
            if active and r < 0.7:
                lines.append(rng.choice(active))
            elif void and r < 0.8:
                lines.append(rng.choice(void))
            else:
                lines.append(_noise(rng, active))
        cases.append(_case(_lines(lines), w.text()))
    return cases
