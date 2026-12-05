import random

from lr.libs import oracle

COUNTRIES = [("AT", 4, 2), ("DE", 5, 1), ("FR", 5, 2), ("IT", 5, 3), ("NL", 4, 1), ("PT", 4, 4), ("SE", 5, 5)]
CITIES = ["berlin", "lyon", "rome", "porto", "malmo", "graz", "utrecht", "bremen", "turin", "nice"]
CARRIERS = ["arrow", "comet", "kite", "pony", "swift"]
SERVICES = ["economy", "rapid", "ground", "priority"]
ACCOUNTS = ["acme", "bolt", "crane", "delta", "ember"]
MAPS = ["aisle", "hall_b", "yard", "depot", "shelf_9"]
MASS_UNITS = ["g", "g", "kg", "lb", "oz"]
COST_UNITS = ["ct", "ct", "ct", "usd", "mil"]
TRIES = 3


def _lines(xs):
    return "".join(x + "\n" for x in xs)


def _postal(rng, digits):
    return "".join(str(rng.randrange(10)) for _ in range(digits))


def _without(text, *prefixes):
    return "".join(x + "\n" for x in text.splitlines() if not x.startswith(prefixes))


class Run:
    """The workflow, driving one oracle client per library."""

    def __init__(self, fixtures, stdin):
        self.gl, self.qu, self.pp, self.lg = (oracle(x, fixtures[x]) for x in ("gridline", "quant", "parcelpost",
                                                                                "ledger"))
        self.grid, self.units, self.post, self.books = (m.connect() for m in (self.gl, self.qu, self.pp, self.lg))
        self.cfg, self.orders = {}, []
        for line in stdin.splitlines():
            f = line.split()
            if f and f[0] == "order":
                self.orders.append(f[1:])
            elif f:
                self.cfg[f[0]] = f[1:]
        self.account, self.dock = self.cfg["account"][0], self.cfg["dock"][0]
        self.map, self.value, self.date = self.cfg["map"][0], self.cfg["value"][0], int(self.cfg["date"][0])
        self.items = {}
        self.shipped = self.cost = self.postage = 0

    def setup(self):
        g = self.grid
        area = g.gl_extent(self.map)
        skus = g.gl_read_rect(self.map, "sku", area)
        stock = g.gl_read_rect(self.map, "stock", area)
        locks = [r for _, r in g.gl_locks(self.map)]
        self.bins = {}
        for y in range(area.h):
            for x in range(area.w):
                i = y * area.w + x
                if skus[i] and not any(r.x <= x < r.x + r.w and r.y <= y < r.y + r.h for r in locks):
                    self.bins.setdefault(skus[i], []).append([x, y, stock[i]])

    def item(self, sku):
        if sku not in self.items:
            try:
                self.items[sku] = (self.units.qu_load(f"mass_{sku}"), self.units.qu_load(f"cost_{sku}"))
            except self.qu.Error as e:
                self.items[sku] = e.kind
        return self.items[sku]

    def shift(self, b, delta, tries):
        n = 0
        while True:
            try:
                self.grid.gl_shift(self.map, "stock", self.gl.Rect(b[0], b[1], 1, 1), delta)
                b[2] += delta
                return None
            except self.gl.Busy as e:
                n += 1
                if n == tries:
                    return e.kind
            except self.gl.Error as e:
                return e.kind

    def put_back(self, taken):
        for b, n in taken:
            self.shift(b, n, None)

    def take(self, sku, qty):
        plan, left = [], qty
        for b in self.bins.get(sku, []):
            if left == 0:
                break
            if b[2] > 0:
                n = min(b[2], left)
                plan.append((b, n))
                left -= n
        if left:
            return None, "short"
        taken = []
        for b, n in plan:
            why = self.shift(b, -n, TRIES)
            if why:
                self.put_back(taken)
                return None, why
            taken.append((b, n))
        return taken, None

    def buy(self, parcel, carrier, service):
        c, pp = self.post, self.pp
        quote = c.pp_get_quote(parcel, carrier, service)
        failed = 0
        while True:
            try:
                return c.pp_buy_label(quote)
            except pp.Retryable:
                failed += 1
                if failed == TRIES:
                    raise
            except pp.Expired:
                quote = c.pp_get_quote(parcel, carrier, service)

    def void(self, label):
        while True:
            try:
                return self.post.pp_void_label(label)
            except self.pp.Retryable:
                pass

    def withdraw(self, amount):
        q = self.qu.Quantity(amount, "ct")
        for n in range(1, TRIES + 1):
            try:
                self.units.qu_withdraw(self.value, q)
                return None
            except self.qu.Busy as e:
                if n == TRIES:
                    return e.kind
            except self.qu.Error as e:
                return e.kind

    def refund(self, amount):
        q = self.qu.Quantity(amount, "ct")
        while True:
            try:
                return self.units.qu_deposit(self.value, q)
            except self.qu.Busy:
                pass

    def book(self, key, carrier, cost, price):
        b, lg = self.books, self.lg
        draft = b.lg_new_draft("ord")
        why = "retryable"
        try:
            for account, amount in (("cogs", cost), ("inventory", -cost), (f"shipping:{carrier}", price),
                                    ("postage", -price)):
                b.lg_draft_add(draft, account, amount)
            for _ in range(TRIES):
                try:
                    return b.lg_post(draft, key, self.date), None
                except lg.Retryable:
                    pass
            try:
                return b.lg_entry_by_key(key), None
            except lg.NotFound:
                pass
        except lg.Error as e:
            why = e.kind
        b.lg_draft_discard(draft)
        return None, why

    def order(self, oid, sku, qty, dst, dims, carrier, service):
        u, c, pp = self.units, self.post, self.pp
        key = f"ord:{oid}"
        try:
            return f"booked {self.books.lg_entry_by_key(key)}"
        except self.lg.NotFound:
            pass
        except self.lg.Error as e:
            return e.kind
        item = self.item(sku)
        if isinstance(item, str):
            return item
        mass, unit_cost = item
        try:
            weight = u.qu_convert(u.qu_scale(mass, qty, 1, "exact"), "g", "ceil").amount
            cost = u.qu_convert(u.qu_scale(unit_cost, qty, 1, "exact"), "ct", "exact").amount
        except self.qu.Error as e:
            return e.kind
        taken, why = self.take(sku, qty)
        if why:
            return why
        try:
            parcel = c.pp_create_parcel(self.account, weight, *dims)
        except pp.Error as e:
            self.put_back(taken)
            return e.kind
        try:
            c.pp_set_route(parcel, self.dock, dst)
            label = self.buy(parcel, carrier, service)
        except pp.Error as e:
            c.pp_cancel_parcel(parcel)
            self.put_back(taken)
            return e.kind
        price = c.pp_label_price(label)
        why = self.withdraw(cost)
        if why:
            why = f"unvalued {why}"
        else:
            seq, why = self.book(key, carrier, cost, price)
            if why:
                self.refund(cost)
                why = f"voided {why}"
        if why:
            self.void(label)
            c.pp_cancel_parcel(parcel)
            self.put_back(taken)
            return why
        self.shipped += 1
        self.cost += cost
        self.postage += price
        return f"shipped {parcel} {label} weight {weight} cost {cost} price {price} as {seq}"

    def go(self, limit=None):
        try:
            self.setup()
        except self.gl.Error as e:
            return f"map: {e.kind}\n"
        out = []
        for oid, sku, qty, dst, length, width, height, carrier, service in self.orders[:limit]:
            dims = (int(length), int(width), int(height))
            out.append(f"{oid}: {self.order(oid, int(sku), int(qty), dst, dims, carrier, service)}")
        try:
            value = self.units.qu_format(self.units.qu_load(self.value))
        except self.qu.Error as e:
            value = e.kind
        out.append(f"shipped {self.shipped} cost {self.cost} postage {self.postage} value {value}")
        return _lines(out)


def solve(case):
    r = Run(case["fixtures"], case["stdin"])
    out = r.go()
    clients = {"gridline": r.grid, "quant": r.units, "parcelpost": r.post, "ledger": r.books}
    return {"stdout": out, "state": {k: v._dump() for k, v in clients.items()},
            "calls": {k: v._calls for k, v in clients.items()}}


class Depot:
    """A parcelpost store with the warehouse's account, built by driving the oracle."""

    def __init__(self, rng, account, ttl, carriers, services, countries, down=(), funds=(400, 1500)):
        zones = sorted({z for _, _, z in countries})
        span = 1 + zones[-1] - zones[0]
        head = [f"ttl {ttl}", "seq 0"]
        head += [f"country {cc} {d} {z}" for cc, d, z in countries]
        head += [f"carrier {c} up" for c in carriers]
        for c in carriers:
            for s in sorted(services[c]):
                base, per_kg = rng.randint(3, 9) * 50, rng.randint(4, 15) * 10
                for z in range(1, span + 1):
                    if z == 1 or rng.random() < 0.95:
                        head.append(f"rate {c} {s} {z} {base + 75 * (z - 1)} {per_kg + 15 * (z - 1)}")
        self.lib = oracle("parcelpost", _lines(head))
        self.c = c = self.lib.connect()
        self.account = account
        self.addresses = {}
        for a in (account, "other"):
            c.pp_open_account(a)
            c.pp_deposit(a, rng.randint(*funds) * 100)
            self.addresses[a] = []
            for _ in range(rng.randint(3, 5) if a == account else 1):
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
    """A ledger store with stock and shipping accounts, built by driving the oracle."""

    def __init__(self, rng, carriers, closed=()):
        self.lib = oracle("ledger", "")
        self.c = c = self.lib.connect()
        c.lg_add_currency("USD", 2)
        for name, kind in (("assets", "asset"), ("inventory", "asset"), ("postage", "asset"), ("equity", "equity"),
                           ("cogs", "expense"), ("shipping", "expense")):
            c.lg_open_account(name, kind, "USD")
        for x in carriers:
            c.lg_open_account(f"shipping:{x}", "expense", "USD")
        self.post(20260105, "fund:1", "fund", ("postage", 500000), ("inventory", 2000000), ("equity", -2500000))
        for name in closed:
            c.lg_close_account(name)

    def post(self, date, key, memo, *lines):
        d = self.c.lg_new_draft(memo)
        for a, v in lines:
            self.c.lg_draft_add(d, a, v)
        return self.c.lg_post(d, key, date)

    def text(self, faults=()):
        return _without(self.c._dump(), "attempts ") + "".join(f"fault {n} {how}\n" for n, how in faults)


def _grid(rng, name, w, h, skus, locks):
    """A gridline store holding one warehouse map, as text."""
    sku = [[0] * w for _ in range(h)]
    stock = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if rng.random() < 0.55:
                sku[y][x] = rng.choice(skus)
                stock[y][x] = rng.choice([0, rng.randint(1, 9), rng.randint(5, 40)])
    out = [f"map {name} {w} {h}"]
    for i in range(1, locks + 1):
        x, y = rng.randrange(w), rng.randrange(h)
        out.append(f"lock {i} {x} {y} {rng.randint(1, max(1, min(3, w - x)))} {rng.randint(1, max(1, min(2, h - y)))}")
    out.append("layer sku")
    out += ["row " + " ".join(map(str, r)) for r in sku]
    out.append("layer stock")
    out += ["row " + " ".join(map(str, r)) for r in stock]
    if rng.random() < 0.3:
        out.append("layer walls")
        out += ["row " + " ".join("0" for _ in range(w)) for _ in range(h)]
    return _lines(out)


def _units(rng, skus, value, value_unit="ct", sealed=False):
    """A quant store with each SKU's unit mass and cost and the stock value, as text."""
    out = ["capacity 100", "dimension money ct", "unit lb mass 2268 5", "unit mil money 1 10", "unit oz mass 567 20",
           "unit usd money 100 1"]
    regs = {}
    for s in skus:
        if rng.random() < 0.05:
            continue
        mu = rng.choice(MASS_UNITS)
        regs[f"mass_{s}"] = (rng.randint(50, 900) if mu in ("g", "oz") else rng.randint(1, 4), mu)
        if mu == "oz":
            regs[f"mass_{s}"] = (rng.randint(2, 40), mu)
        if rng.random() < 0.05:
            continue
        cu = rng.choice(COST_UNITS)
        amount = rng.randint(1, 60) if cu == "usd" else rng.randint(50, 9000)
        if cu == "mil" and rng.random() < 0.7:
            amount = amount // 10 * 10
        regs[f"cost_{s}"] = (amount, cu)
    regs["value"] = (value, value_unit)
    for r in sorted(regs):
        a, u = regs[r]
        out.append(f"register {r} {a} {u}" + (" sealed" if r == "value" and sealed else ""))
    return _lines(out)


def _order(oid, sku, qty, dst, dims, carrier, service):
    return f"order {oid} {sku} {qty} {dst} {dims[0]} {dims[1]} {dims[2]} {carrier} {service}"


def _stdin(account, dock, mapname, date, orders):
    return _lines([f"account {account}", f"dock {dock}", f"map {mapname}", "value value", f"date {date}"]
                  + [_order(*o) for o in orders])


def _earlier(fixtures, stdin, count):
    """The stores after an earlier run that handled the first count orders."""
    r = Run(fixtures, stdin)
    r.go(count)
    return r


def _strip(r, fixtures):
    """Fault-free texts of an earlier run's stores, ready for new faults."""
    out = dict(fixtures)
    out["gridline"] = r.grid._dump()
    out["quant"] = r.units._dump()
    r.post._fails, r.post._tries = set(), {}
    out["parcelpost"] = r.post._dump()
    out["ledger"] = _without(r.books._dump(), "attempts ", "fault ")
    return out


def _faults(rng, fixtures, account, mapname, n, jam=0):
    """Adds scripted failures to fault-free texts."""
    out = dict(fixtures)
    busy = []
    k = 1
    while k < 3 * n + 4:
        if rng.random() < rng.choice([0.0, 0.1, 0.25]):
            run = rng.choice([1, 1, 2, 3, 3])
            busy += [f"busy {mapname} stock {k + i}" for i in range(run)]
            k += run
        k += 1
    out["gridline"] += _lines(busy)
    if jam:
        out["quant"] += f"jam value {jam}\n"
    fails = []
    for op, most in (("label", 3 * n + 5), ("void", n + 3)):
        k = 1
        while k < most:
            if rng.random() < 0.25:
                run = rng.choice([1, 1, 2, 3, 3])
                fails += [f"fail {op} {account} {k + i}" for i in range(run)]
                k += run
            k += 1
    out["parcelpost"] = _place_fails(out["parcelpost"], fails)
    density = rng.choice([0.0, 0.1, 0.3, 0.5])
    kinds = rng.choice([["fail", "lost"], ["fail", "fail", "lost"], ["lost"]])
    out["ledger"] += "".join(f"fault {k} {rng.choice(kinds)}\n" for k in range(1, 3 * n + 4)
                             if rng.random() < density)
    return out


def _place_fails(text, fails):
    """Parcelpost reads fail lines before the accounts; keep its dump order."""
    lines = text.splitlines()
    i = next(i for i, x in enumerate(lines) if x.startswith("account "))
    return _lines(lines[:i] + sorted(fails) + lines[i:])


def _world(rng, n, big=False):
    """Fault-free stores and the orders of one case."""
    carriers = sorted(rng.sample(CARRIERS, rng.randint(2, 4)))
    services = {x: rng.sample(SERVICES, rng.randint(1, 3)) for x in carriers}
    countries = sorted(rng.sample(COUNTRIES, rng.randint(2, 5)))
    account = rng.choice(ACCOUNTS)
    down = [x for x in carriers if rng.random() < 0.1]
    depot = Depot(rng, account, rng.randint(1, 4), carriers, services, countries, down,
                  funds=(400, 1500) if rng.random() < 0.9 else (3, 15))
    booked = [x for x in carriers if rng.random() < 0.9]
    closed = [f"shipping:{x}" for x in booked if rng.random() < 0.08]
    books = Books(rng, booked, closed)
    mapname = rng.choice(MAPS)
    skus = rng.sample(range(100, 140), rng.randint(3, 8))
    w, h = (rng.randint(4, 14), rng.randint(3, 9)) if not big else (rng.randint(30, 64), rng.randint(20, 40))
    grid = _grid(rng, mapname, w, h, skus, rng.choice([0, 1, 2, 4]))
    unit = rng.choice(["ct"] * 8 + ["mil", "usd"])
    value = rng.randint(200, 4000) * 1000 if rng.random() < 0.9 else rng.randint(1, 50) * 100
    units = _units(rng, skus, value * (10 if unit == "mil" else 1) // (100 if unit == "usd" else 1), unit,
                   sealed=rng.random() < 0.04)
    addrs = depot.addresses[account]
    dock = addrs[0]
    orders = []
    for i in range(n):
        r = rng.random()
        dst = rng.choice(addrs[1:])
        if r < 0.03:
            dst = dock
        elif r < 0.05:
            dst = depot.addresses["other"][0]
        elif r < 0.07:
            dst = rng.choice(["A9999", "B1"])
        sku = rng.choice(skus) if rng.random() < 0.95 else rng.choice([7, 99, 140])
        qty = rng.choice([1, 1, 2, 3, rng.randint(1, 12), rng.randint(10, 60)])
        if rng.random() < 0.02:
            qty = rng.choice([20000, 0])
        dims = (rng.randint(5, 80), rng.randint(5, 60), rng.randint(2, 50))
        if rng.random() < 0.02:
            dims = (0, dims[1], dims[2])
        x = rng.choice(carriers)
        service = rng.choice(depot.services(x)) if rng.random() < 0.93 else rng.choice(SERVICES)
        oid = f"o{i + 1}" if rng.random() < 0.97 else rng.choice(["Ord9", "o" + "9" * 40])
        orders.append((oid, sku, qty, dst, dims, x, service))
    for _ in range(rng.randint(0, 2)):
        orders.insert(rng.randint(0, len(orders)), rng.choice(orders))
    date = rng.choice([20260315, 20260402, 20260228])
    if rng.random() < 0.04:
        books.c.lg_close_period(date // 100)
    fixtures = {"gridline": grid, "quant": units, "parcelpost": depot.text(), "ledger": books.text()}
    return fixtures, _stdin(account, dock, mapname if rng.random() < 0.97 else "nomap", date, orders), account, \
        mapname, len(orders)


def hidden(rng):
    cases = []
    for k in range(40):
        big = k >= 34
        fixtures, stdin, account, mapname, n = _world(rng, rng.randint(2, 12) if not big else rng.randint(50, 70), big)
        if rng.random() < 0.6:
            fixtures = _strip(_earlier(fixtures, stdin, rng.randint(1, n)), fixtures)
        fx = _faults(rng, fixtures, account, mapname, n, jam=rng.choice([0, 0, 0, 1, 2, 3, 5]))
        cases.append({"stdin": stdin, "fixtures": fx})
    return cases


def _default():
    rng = random.Random("d17-x-depot")
    depot = Depot(rng, "crane", 2, ["arrow", "comet", "kite"],
                  {"arrow": ["ground", "rapid"], "comet": ["ground"], "kite": ["economy"]},
                  [("DE", 5, 1), ("FR", 5, 2), ("NL", 4, 1)], down=["comet"])
    books = Books(rng, ["arrow", "comet", "kite"], closed=["shipping:kite"])
    grid = _lines([
        "map aisle 8 4",
        "lock 1 6 0 2 2",
        "layer sku",
        "row 101 101 0 102 0 103 101 103",
        "row 0 104 104 0 102 0 101 0",
        "row 105 0 101 0 103 0 102 0",
        "row 0 106 0 105 0 104 0 101",
        "layer stock",
        "row 4 2 0 30 0 6 50 9",
        "row 0 12 3 0 25 0 40 0",
        "row 1 0 7 0 0 0 5 0",
        "row 0 8 0 2 0 9 0 3",
    ])
    units = _lines(["capacity 100", "dimension money ct", "unit lb mass 2268 5", "unit mil money 1 10",
                    "unit oz mass 567 20", "unit usd money 100 1",
                    "register cost_101 1250 ct", "register cost_102 12 usd", "register cost_103 125 mil",
                    "register cost_104 899 ct", "register cost_106 40 usd",
                    "register mass_101 2 lb", "register mass_102 750 g", "register mass_103 12 oz",
                    "register mass_104 3 kg", "register mass_105 400 g", "register mass_106 9 kg",
                    "register value 250000 ct"])
    a = depot.addresses["crane"]
    dock, to = a[0], a[1:]
    head = ("crane", dock, "aisle", 20260315)
    inputs = [
        _stdin(*head, [("o1", 101, 3, to[0], (30, 20, 10), "arrow", "ground"),
                       ("o2", 102, 2, to[1], (20, 20, 20), "arrow", "rapid"),
                       ("o3", 103, 3, to[0], (10, 10, 10), "arrow", "ground"),
                       ("o4", 104, 16, to[2], (40, 30, 30), "arrow", "ground"),
                       ("o5", 101, 6, to[1], (30, 20, 10), "arrow", "ground"),
                       ("o6", 105, 1, to[0], (10, 10, 10), "arrow", "ground"),
                       ("o1", 101, 3, to[0], (30, 20, 10), "arrow", "ground")]),
        _stdin(*head, [("o7", 103, 2, to[0], (10, 10, 10), "comet", "ground"),
                       ("o8", 106, 8, to[1], (60, 40, 40), "arrow", "ground"),
                       ("o9", 104, 2, dock, (20, 20, 20), "arrow", "ground"),
                       ("o10", 101, 20, to[0], (30, 20, 10), "kite", "economy"),
                       ("o11", 102, 1, to[2], (20, 20, 20), "arrow", "priority"),
                       ("o12", 101, 2, to[1], (20, 10, 10), "arrow", "rapid"),
                       ("o13", 107, 1, to[1], (20, 10, 10), "arrow", "rapid")]),
        _stdin(*head, [(f"b{i}", 102, 2 + i, to[i % 3], (20, 20, 20), "arrow", "ground") for i in range(6)]),
        _stdin(*head, [("o1", 101, 3, to[0], (30, 20, 10), "arrow", "ground"),
                       ("Big", 101, 3, to[0], (30, 20, 10), "arrow", "ground"),
                       ("o14", 104, 1, "A99", (10, 10, 10), "arrow", "ground")]),
        _stdin("crane", dock, "hall", 20260315, [("o1", 101, 3, to[0], (30, 20, 10), "arrow", "ground")]),
    ]
    clean = {"gridline": grid, "quant": units, "parcelpost": depot.text(), "ledger": books.text()}
    early = _stdin(*head, [("o1", 101, 3, to[0], (30, 20, 10), "arrow", "ground")])
    fixtures = _strip(_earlier(clean, early, 1), clean)
    fixtures["gridline"] += _lines(["busy aisle stock 2", "busy aisle stock 5", "busy aisle stock 6",
                                    "busy aisle stock 7"])
    fixtures["quant"] += "jam value 1\n"
    fixtures["parcelpost"] = _place_fails(fixtures["parcelpost"], ["fail label crane 2", "fail label crane 6",
                                                                   "fail label crane 7", "fail label crane 8",
                                                                   "fail void crane 1"])
    fixtures["ledger"] += _lines(["fault 2 fail", "fault 3 lost", "fault 5 fail", "fault 6 fail", "fault 7 fail"])
    return fixtures, inputs


FIXTURES, INPUTS = _default()


def public():
    return [{"stdin": s, "fixtures": dict(FIXTURES)} for s in INPUTS]
