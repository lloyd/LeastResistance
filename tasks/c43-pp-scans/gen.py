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
    return World(random.Random("parcelpost-c43"), accounts=2, down=[],
                 targets=["labeled", "labeled", "in_transit", "in_transit", "out_for_delivery", "held", "delivered",
                          "voided", "lost"])


DEFAULT = _default()
FIXTURE = DEFAULT.text()
_ORDER = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"]


def solve(case):
    lib = oracle("parcelpost", case["fixtures"]["parcelpost"])
    c = lib.connect()
    found, status, touched, out = {}, {}, [], []
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        t = f[0]
        if t not in found:
            try:
                found[t] = c.pp_find_tracking(t)
            except lib.Invalid:
                found[t] = "invalid"
            except lib.NotFound:
                found[t] = "unknown"
        p = found[t]
        if p in ("invalid", "unknown"):
            out.append(f"{t} {p}")
            continue
        if p not in touched:
            touched.append(p)
        try:
            if f[1] == "scan":
                status[p] = c.pp_scan(p, f[2], f[3])
            elif f[1] == "hold":
                c.pp_hold(p, f[2])
                status[p] = "held"
            else:
                status[p] = c.pp_release(p)
            out.append(f"{t} {status[p]}")
        except lib.Illegal:
            out.append(f"{t} rejected")
        except lib.Invalid:
            out.append(f"{t} invalid")
    for p in touched:
        if p not in status:
            status[p] = c.pp_parcel_status(p)
    counts = {s: sum(1 for p in touched if status[p] == s) for s in _ORDER}
    out.append(f"summary {len(touched)}")
    out.extend(f"  {s} {counts[s]}" for s in _ORDER if counts[s])
    return {"stdout": _lines(out), "state": {"parcelpost": c._dump()}, "calls": {"parcelpost": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"parcelpost": fixture}}


def _trackings(w):
    out = []
    for n in sorted(w.c._labels):
        lb = w.c._labels[n]
        out.append((f"{lb['carrier'].upper()}{n:06d}", lb["status"]))
    return out


_CODES = ["accept", "arrive", "depart", "out", "miss", "deliver", "lose"]
_NEXT = {"labeled": ["accept"], "in_transit": ["arrive", "depart", "arrive", "depart", "out"],
         "out_for_delivery": ["deliver", "deliver", "miss"]}


def _line(rng, w, t, status):
    r = rng.random()
    if r < 0.06:
        return f"{t} hold {rng.choice(REASONS)}"
    if r < 0.1:
        return f"{t} release"
    if r < 0.13:
        return f"{t} scan {rng.choice(['fly', 'Arrive', 'out'])} {rng.choice(['depot', 'Depot', 'x' * 17])}"
    if r < 0.25:
        return f"{t} scan {rng.choice(_CODES)} {rng.choice(PLACES)}"
    if status == "held":
        return f"{t} release"
    code = rng.choice(_NEXT.get(status, _CODES))
    return f"{t} scan {code} {rng.choice(PLACES)}"


def public():
    t = [x for x, _ in _trackings(DEFAULT)]
    return [
        _case(_lines([f"{t[0]} scan accept depot", f"{t[0]} scan out depot", f"{t[2]} hold customs",
                      f"{t[2]} scan arrive hub_north", f"{t[2]} release", f"{t[2]} scan out van_7",
                      f"{t[2]} scan deliver main_st"])),
        _case(_lines([f"{t[7]} scan accept depot", f"{t[1]} scan fly depot", f"{t[1]} scan accept Depot",
                      f"{t[1]} scan accept depot", f"{t[5]} release", f"{t[5]} release", "NOPE000001 scan out x",
                      "nope scan out x"])),
        _case(_lines([f"{t[4]} scan miss dock_2", f"{t[4]} hold weather", f"{t[6]} scan arrive depot",
                      f"{t[3]} scan lose airport", f"{t[3]} scan arrive airport"])),
        _case(_lines([f"{x} scan accept hub_south" for x in t] + [f"{x} scan out hub_south" for x in t])),
        _case(_lines([f"{t[1]} scan accept a", f"{t[1]} scan depart b", f"{t[1]} scan arrive c",
                      f"{t[1]} scan out d", f"{t[1]} hold address_check", f"{t[1]} hold again",
                      f"{t[1]} release", f"{t[1]} scan deliver e"])),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        w = World(rng, accounts=rng.randint(1, 3), parcels=rng.randint(3, 15 if n < 30 else 40))
        ts = _trackings(w)
        cur, prev = {}, {}
        for t, s in ts:
            if s == "active":
                p = w.c._parcels[w.c._labels[int(t.lstrip("ABCDEFGHIJKLMNOPQRSTUVWXYZ"))]["parcel"]]
                cur[t], prev[t] = p["status"], p["prev"]
        active = list(cur)
        lines = []
        for _ in range(rng.randint(1, 25 if n < 30 else 200)):
            r = rng.random()
            moving = [x for x in active if cur[x] not in ("delivered", "lost")]
            if r < 0.88 and active:
                if not moving:
                    break
                t = rng.choice(moving if rng.random() < 0.9 else active)
                lines.append(_line(rng, w, t, cur[t]))
                f = lines[-1].split()
                if f[1] == "scan" and (f[2], cur[t]) in w.lib._SCANS and f[3] in PLACES:
                    cur[t] = w.lib._SCANS[(f[2], cur[t])]
                elif f[1] == "hold" and cur[t] in ("in_transit", "out_for_delivery") and f[2] in REASONS:
                    prev[t], cur[t] = cur[t], "held"
                elif f[1] == "release" and cur[t] == "held":
                    cur[t] = prev.get(t, "in_transit")
            else:
                t = rng.choice([x for x, _ in ts] + ["ATLAS000001", "atlas000002", "X1"])
                lines.append(f"{t} scan {rng.choice(_CODES)} {rng.choice(PLACES)}")
        if not lines:
            lines.append(f"{rng.choice(ts)[0] if ts else 'ATLAS000001'} scan arrive depot")
        cases.append(_case(_lines(lines), w.text()))
    return cases
