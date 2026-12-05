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
    w = World(random.Random("parcelpost-c44"), accounts=2, down=[],
              targets=["delivered", "delivered", "labeled", "in_transit", "delivered", "labeled", "voided",
                       "delivered"])
    lb = w.c._labels[int(w.c.pp_parcel_label(w.parcels[4])[1:])]
    w.c._carriers[lb["carrier"]] = False
    poor = w.c._parcels[int(w.parcels[7][1:])]["account"]
    w.c.pp_withdraw(poor, w.c.pp_balance(poor) - 150)
    return w


DEFAULT = _default()
FIXTURE = DEFAULT.text()
_WHY = {"unavailable": "carrier down", "not_found": "no service", "insufficient": "insufficient funds"}


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    out = []
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "statement":
            out += _statement(lib, c, f[1])
            continue
        head = f"{f[0]} {f[1]}"
        try:
            p = c.pp_find_tracking(f[1])
        except lib.Invalid:
            out.append(f"{head} invalid")
            continue
        except lib.NotFound:
            out.append(f"{head} unknown")
            continue
        if f[0] == "refund":
            try:
                out.append(f"{head} {c.pp_void_label(c.pp_parcel_label(p))}")
            except lib.Conflict:
                out.append(f"{head} in use")
            continue
        try:
            r = c.pp_create_return(p)
        except lib.Conflict:
            out.append(f"{head} not returnable")
            continue
        carrier, service = c.pp_label_carrier(c.pp_parcel_label(p))
        try:
            label = c.pp_buy_label(c.pp_get_quote(r, carrier, service))
        except (lib.Unavailable, lib.NotFound, lib.Insufficient) as e:
            c.pp_cancel_parcel(r)
            out.append(f"{head} failed {_WHY[e.kind]}")
            continue
        out.append(f"{head} {r} {c.pp_label_tracking(label)} {c.pp_label_price(label)}")
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _statement(lib, c, account):
    try:
        n = c.pp_ledger_size(account)
    except lib.Invalid:
        return [f"statement {account} invalid"]
    except lib.NotFound:
        return [f"statement {account} unknown"]
    entries = c.pp_ledger(account, max(0, n - 5), 5) if n else []
    return [f"statement {account} {c.pp_balance(account)}"] + [f"  {a} {m}" for a, m in entries]


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _tracking(w, p):
    n = int(w.c.pp_parcel_label(p)[1:])
    return f"{w.c._labels[n]['carrier'].upper()}{n:06d}"


def public():
    w = DEFAULT
    t = [_tracking(w, p) if w.c._parcels[int(p[1:])]["status"] != "created" else "" for p in w.parcels]
    void = [f"{lb['carrier'].upper()}{n:06d}" for n, lb in sorted(w.c._labels.items()) if lb["status"] == "void"]
    a, b = w.accounts
    return [
        _case(_lines([f"return {t[0]}", f"refund {t[2]}", f"refund {t[3]}", f"return {t[0]}", f"statement {a}",
                      f"statement {b}"])),
        _case(_lines([f"return {t[4]}", f"return {t[7]}", f"refund {t[2]}", f"refund {t[2]}", f"return {t[3]}",
                      f"refund {void[0]}"])),
        _case(_lines([f"return {t[1]}", "return atlas000001", "refund NOPE000001", "statement nobody",
                      "statement No_Body", f"statement {b}"])),
        _case(_lines([f"return {x}" for x in t if x] + [f"refund {x}" for x in t if x] + [f"statement {a}"])),
        _case(_lines([f"refund {t[5]}", f"statement {a}", f"statement {b}", f"return {t[7]}", f"statement {b}"])),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        kinds = ["delivered", "labeled", "in_transit", "created", "voided", "cancelled", "held"]
        targets = rng.choices(kinds, [6, 3, 2, 1, 1, 1, 1], k=rng.randint(3, 14 if n < 30 else 40))
        w = World(rng, accounts=rng.randint(1, 3), targets=targets, rich=rng.random() < 0.6)
        tracks = [f"{lb['carrier'].upper()}{k:06d}" for k, lb in sorted(w.c._labels.items())]
        delivered = [_tracking(w, p) for p in w.parcels if w.c._parcels[int(p[1:])]["status"] == "delivered"]
        labeled = [_tracking(w, p) for p in w.parcels if w.c._parcels[int(p[1:])]["status"] == "labeled"]
        rng.shuffle(delivered)
        rng.shuffle(labeled)
        lines = []
        for _ in range(rng.randint(1, 12 if n < 30 else 80)):
            r = rng.random()
            if r < 0.3 and delivered:
                lines.append(f"return {delivered.pop()}")
            elif r < 0.45 and labeled:
                lines.append(f"refund {labeled.pop()}")
            elif r < 0.7 and tracks:
                lines.append(f"{rng.choice(['refund', 'return'])} {rng.choice(tracks)}")
            elif r < 0.85:
                lines.append(f"statement {rng.choice(w.accounts + ['nobody', 'Acme'])}")
            else:
                lines.append(f"{rng.choice(['refund', 'return'])} {rng.choice(['ATLAS000001', 'atlas01', 'X999999'])}")
        cases.append(_case(_lines(lines), w.text()))
    return cases
