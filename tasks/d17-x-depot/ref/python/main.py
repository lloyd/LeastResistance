import sys

import gridline
import ledger
import parcelpost
import quant

TRIES = 3


class Bin:
    def __init__(self, x, y, stock):
        self.x, self.y, self.stock = x, y, stock


class Depot:
    def __init__(self, cfg):
        self.grid, self.units = gridline.connect(), quant.connect()
        self.post, self.books = parcelpost.connect(), ledger.connect()
        self.account, self.dock = cfg["account"][0], cfg["dock"][0]
        self.map, self.value = cfg["map"][0], cfg["value"][0]
        self.date = int(cfg["date"][0])
        self.items = {}
        self.shipped = self.cost = self.postage = 0

    def setup(self):
        """Reads the map once: the bins of every SKU, in row-major order,
        leaving out locked cells."""
        grid = self.grid
        area = grid.@@gl_extent(«self.map»)
        skus = grid.@@gl_read_rect(«self.map, "sku", area»)
        stock = grid.@@gl_read_rect(«self.map, "stock", area»)
        locks = [r for _, r in grid.@@gl_locks(«self.map»)]
        self.bins = {}
        for y in range(area.h):
            for x in range(area.w):
                i = y * area.w + x
                if skus[i] and not any(r.x <= x < r.x + r.w and r.y <= y < r.y + r.h for r in locks):
                    self.bins.setdefault(skus[i], []).append(Bin(x, y, stock[i]))

    def item(self, sku):
        """The SKU's unit mass and unit cost, loaded once per run."""
        if sku not in self.items:
            try:
                self.items[sku] = (self.units.@@qu_load(«f"mass_{sku}"»), self.units.@@qu_load(«f"cost_{sku}"»))
            except quant.Error as e:
                self.items[sku] = e.kind
        return self.items[sku]

    def shift(self, b, delta, tries):
        """Shifts a bin's stock, trying again while busy, up to tries attempts
        (None for no limit)."""
        n = 0
        while True:
            try:
                self.grid.@@gl_shift(«self.map, "stock", gridline.Rect(b.x, b.y, 1, 1), delta»)
                b.stock += delta
                return
            except gridline.Busy:
                n += 1
                if n == tries:
                    raise

    def put_back(self, taken):
        for b, n in taken:
            self.shift(b, n, None)

    def take(self, sku, qty):
        """Takes qty units from the SKU's bins; the bins and amounts taken."""
        plan, left = [], qty
        for b in self.bins.get(sku, []):
            if left == 0:
                break
            if b.stock > 0:
                n = min(b.stock, left)
                plan.append((b, n))
                left -= n
        if left:
            raise LookupError("short")
        taken = []
        try:
            for b, n in plan:
                self.shift(b, -n, TRIES)
                taken.append((b, n))
        except gridline.Error:
            self.put_back(taken)
            raise
        return taken

    def buy(self, parcel, carrier, service):
        post = self.post
        quote = post.@@pp_get_quote(«parcel, carrier, service»)
        failed = 0
        while True:
            try:
                return post.@@pp_buy_label(«quote»)
            except parcelpost.Retryable:
                failed += 1
                if failed == TRIES:
                    raise
            except parcelpost.Expired:
                quote = post.@@pp_get_quote(«parcel, carrier, service»)

    def void(self, label):
        while True:
            try:
                return self.post.@@pp_void_label(«label»)
            except parcelpost.Retryable:
                pass

    def withdraw(self, amount):
        q = quant.Quantity(amount, "ct")
        for n in range(1, TRIES + 1):
            try:
                return self.units.@@qu_withdraw(«self.value, q»)
            except quant.Busy:
                if n == TRIES:
                    raise

    def refund(self, amount):
        q = quant.Quantity(amount, "ct")
        while True:
            try:
                return self.units.@@qu_deposit(«self.value, q»)
            except quant.Busy:
                pass

    def book(self, key, carrier, cost, price):
        """The entry's sequence number, or the kind of the failure."""
        books = self.books
        draft = books.@@lg_new_draft(«"ord"»)
        why = "retryable"
        try:
            for account, amount in (("cogs", cost), ("inventory", -cost), (f"shipping:{carrier}", price),
                                    ("postage", -price)):
                books.@@lg_draft_add(«draft, account, amount»)
            for _ in range(TRIES):
                try:
                    return books.@@lg_post(«draft, key, self.date»)
                except ledger.Retryable:
                    pass
            # A retryable failure may hide a commit, and only the key can tell.
            try:
                return books.@@lg_entry_by_key(«key»)
            except ledger.NotFound:
                pass
        except ledger.Error as e:
            why = e.kind
        books.@@lg_draft_discard(«draft»)
        return why

    def order(self, oid, sku, qty, dst, dims, carrier, service):
        units, post = self.units, self.post
        key = f"ord:{oid}"
        try:
            return f"booked {self.books.@@lg_entry_by_key(«key»)}"
        except ledger.NotFound:
            pass
        except ledger.Error as e:
            return e.kind
        item = self.item(sku)
        if isinstance(item, str):
            return item
        mass, unit_cost = item
        try:
            total_mass = units.@@qu_scale(«mass, qty, 1, "exact"»)
            weight = units.@@qu_convert(«total_mass, "g", "ceil"»).amount
            total_cost = units.@@qu_scale(«unit_cost, qty, 1, "exact"»)
            cost = units.@@qu_convert(«total_cost, "ct", "exact"»).amount
        except quant.Error as e:
            return e.kind
        try:
            taken = self.take(sku, qty)
        except LookupError:
            return "short"
        except gridline.Error as e:
            return e.kind
        length, width, height = dims
        try:
            parcel = post.@@pp_create_parcel(«self.account, weight, length, width, height»)
        except parcelpost.Error as e:
            self.put_back(taken)
            return e.kind
        try:
            post.@@pp_set_route(«parcel, self.dock, dst»)
            label = self.buy(parcel, carrier, service)
        except parcelpost.Error as e:
            post.@@pp_cancel_parcel(«parcel»)
            self.put_back(taken)
            return e.kind
        price = post.@@pp_label_price(«label»)
        try:
            self.withdraw(cost)
        except quant.Error as e:
            why = f"unvalued {e.kind}"
        else:
            seq = self.book(key, carrier, cost, price)
            if not isinstance(seq, str):
                self.shipped += 1
                self.cost += cost
                self.postage += price
                return f"shipped {parcel} {label} weight {weight} cost {cost} price {price} as {seq}"
            self.refund(cost)
            why = f"voided {seq}"
        self.void(label)
        post.@@pp_cancel_parcel(«parcel»)
        self.put_back(taken)
        return why

    def summary(self):
        try:
            held = self.units.@@qu_load(«self.value»)
            value = self.units.@@qu_format(«held»)
        except quant.Error as e:
            value = e.kind
        return f"shipped {self.shipped} cost {self.cost} postage {self.postage} value {value}"


def main():
    cfg, orders = {}, []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f and f[0] == "order":
            orders.append(f[1:])
        elif f:
            cfg[f[0]] = f[1:]
    d = Depot(cfg)
    try:
        d.setup()
    except gridline.Error as e:
        print(f"map: {e.kind}")
        return
    out = []
    for oid, sku, qty, dst, length, width, height, carrier, service in orders:
        dims = (int(length), int(width), int(height))
        out.append(f"{oid}: {d.order(oid, int(sku), int(qty), dst, dims, carrier, service)}")
    out.append(d.summary())
    sys.stdout.write("".join(x + "\n" for x in out))


main()
