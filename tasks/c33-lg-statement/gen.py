from lr.libs import oracle

_EXTRA = [("EUR", 2), ("JPY", 0), ("KWD", 3), ("GBP", 2), ("CHF", 2)]
_LEAVES = {
    "asset": ["bank", "cash", "savings", "broker", "wallet"],
    "liability": ["card", "loan", "tax_due"],
    "equity": ["opening", "retained"],
    "income": ["salary", "bonus", "interest", "gifts"],
    "expense": ["food", "rent", "travel", "fuel", "books", "gym", "fees", "misc"],
}
_TOPS = {"asset": "assets", "liability": "liabilities", "equity": "equity", "income": "income", "expense": "expenses"}


def _strip(text):
    return "".join(line + "\n" for line in text.splitlines() if not line.startswith("attempts "))


class _Book:
    """A store built by driving the oracle, so every fixture is valid."""

    def __init__(self):
        self.lib = oracle("ledger", "")
        self.c = self.lib.connect()

    def post(self, date, key, memo, *lines):
        d = self.c.lg_new_draft(memo)
        for a, v in lines:
            self.c.lg_draft_add(d, a, v)
        return self.c.lg_post(d, key, date)

    def text(self):
        return _strip(self.c._dump())


def _date(rng, months, i, n):
    """The i-th of n increasing dates spread over the given months."""
    m = months[min(len(months) - 1, i * len(months) // max(1, n))]
    return m * 100 + rng.randint(1, 28)


def random_book(rng, entries=None, extra_currencies=None, leaves=None, fx=True, reversals=True, fx_accounts=True):
    b = _Book()
    c = b.c
    cur = [("USD", 2)] + rng.sample(_EXTRA, rng.randint(1, 3) if extra_currencies is None else extra_currencies)
    for code, scale in sorted(cur):
        c.lg_add_currency(code, scale)
    codes = [code for code, _ in cur]
    for base in codes:
        for quote in codes:
            if base != quote and rng.random() < 0.7:
                den = rng.choice([100, 1000, 10000, rng.randint(1, 10**5)])
                c.lg_set_rate(base, quote, rng.randint(max(1, den // 300), min(10**6, den * 300)), den)
    usd = {}
    for kind, top in _TOPS.items():
        c.lg_open_account(top, kind, "USD")
        k = rng.randint(1, len(_LEAVES[kind])) if leaves is None else min(leaves, len(_LEAVES[kind]))
        names = [f"{top}:{x}" for x in rng.sample(_LEAVES[kind], k)]
        if kind == "equity" and "equity:opening" not in names:
            names.append("equity:opening")
        for n in list(names):
            c.lg_open_account(n, kind, "USD")
            if rng.random() < 0.25:
                sub = f"{n}:{rng.choice(['main', 'joint', 'old', 'x1'])}"
                c.lg_open_account(sub, kind, "USD")
                names.append(sub)
        usd[kind] = names
    other = {}
    for code in codes[1:]:
        low = code.lower()
        for kind, name in (("asset", f"{low}_cash"), ("equity", f"{low}_opening"), ("expense", f"{low}_spend")):
            c.lg_open_account(name, kind, code)
        other[code] = [f"{low}_cash", f"{low}_opening", f"{low}_spend"]
    for code in codes:
        if fx_accounts:
            c.lg_open_account(f"fx_{code.lower()}", "equity", code)
    n = rng.randint(20, 160) if entries is None else entries
    months = [202511, 202512, 202601, 202602, 202603]
    seqs = []
    for i in range(n):
        date = _date(rng, months, i, n)
        key = rng.choice(["", "", f"imp:{i:04d}", f"bank:{rng.randrange(10**5):05d}"])
        if key and c._by_key(key):
            key = ""
        r = rng.random()
        if reversals and r < 0.07 and seqs:
            s = rng.choice(seqs)
            if not c.lg_entry_reversed_by(s) and c.lg_entry_date(s) <= date:
                seqs.append(c.lg_reverse(s, key, date))
                continue
        if fx and fx_accounts and r < 0.17 and len(codes) > 1:
            a, q = rng.sample(codes, 2)
            if (a, q) in c._rates:
                src = rng.choice([x for x in (usd["asset"] if a == "USD" else other[a][:1])])
                dst = rng.choice([x for x in (usd["asset"] if q == "USD" else other[q][:1])])
                amt = rng.randint(100, 200000)
                got = c.lg_convert(a, q, amt)
                if 0 < got <= 10**9:
                    seqs.append(b.post(date, key, "exchange", (src, -amt), (f"fx_{a.lower()}", amt),
                                       (f"fx_{q.lower()}", -got), (dst, got)))
                    continue
        if r < 0.3 and len(codes) > 1:
            code = rng.choice(codes[1:])
            x, y = rng.sample(other[code], 2)
            amt = rng.randint(1, 90000)
            seqs.append(b.post(date, key, rng.choice(["cash", "trip", "gift"]), (x, amt), (y, -amt)))
            continue
        kinds = rng.choice([("expense", "asset"), ("expense", "liability"), ("asset", "income"), ("asset", "equity"),
                            ("liability", "asset"), ("asset", "asset")])
        x = rng.choice(usd[kinds[0]])
        y = rng.choice([a for a in usd[kinds[1]] if a != x] or usd["equity"])
        amt = rng.choice([rng.randint(1, 999), rng.randint(1000, 99999), rng.randint(10**5, 10**7)])
        if rng.random() < 0.15 and amt > 1:
            z = rng.choice([a for a in usd[kinds[0]] if a not in (x, y)] or [None])
            if z:
                part = rng.randint(1, amt - 1)
                seqs.append(b.post(date, key, "split", (x, amt - part), (z, part), (y, -amt)))
                continue
        seqs.append(b.post(date, key, rng.choice(["rent", "groceries", "salary", "transfer", "fuel", "fees", "misc"]),
                           (x, amt), (y, -amt)))
    for name in sorted(c._accounts):
        if rng.random() < 0.08 and not c.lg_children(name, "", 1) and c.lg_balance(name, c.lg_last_seq()) == 0:
            c.lg_close_account(name)
    for p in months[:rng.randint(0, 2)]:
        c.lg_close_period(p)
    return b


def _default_book():
    """The store every public case shares: three currencies, a small chart,
    a few months of entries and a busy cash account."""
    b = _Book()
    c = b.c
    for code, scale in (("EUR", 2), ("JPY", 0), ("USD", 2)):
        c.lg_add_currency(code, scale)
    for base, quote, num, den in (("EUR", "USD", 10850, 10000), ("USD", "EUR", 9217, 10000),
                                  ("USD", "JPY", 15625, 10000), ("JPY", "USD", 64, 100)):
        c.lg_set_rate(base, quote, num, den)
    chart = [("assets", "asset", "USD"), ("assets:bank", "asset", "USD"), ("assets:cash", "asset", "USD"),
             ("equity", "equity", "USD"), ("equity:opening", "equity", "USD"), ("equity:retained", "equity", "USD"),
             ("euro", "asset", "EUR"), ("euro:bank", "asset", "EUR"), ("expenses", "expense", "USD"),
             ("expenses:food", "expense", "USD"), ("expenses:old", "expense", "USD"), ("expenses:rent", "expense", "USD"),
             ("expenses:travel", "expense", "USD"), ("fx_eur", "equity", "EUR"), ("fx_usd", "equity", "USD"),
             ("income", "income", "USD"), ("income:salary", "income", "USD"), ("liabilities", "liability", "USD"),
             ("liabilities:card", "liability", "USD"), ("opening_eur", "equity", "EUR"), ("yen", "asset", "JPY"),
             ("yen:wallet", "asset", "JPY"), ("opening_jpy", "equity", "JPY")]
    for name, kind, code in chart:
        c.lg_open_account(name, kind, code)
    b.post(20260102, "open:usd", "opening", ("assets:bank", 500000), ("equity:opening", -500000))
    b.post(20260102, "open:eur", "opening", ("euro:bank", 120000), ("opening_eur", -120000))
    b.post(20260105, "", "rent", ("expenses:rent", 145000), ("assets:bank", -145000))
    b.post(20260109, "card:0109", "groceries", ("expenses:food", 8645), ("liabilities:card", -8645))
    b.post(20260115, "pay:0115", "salary", ("assets:bank", 320000), ("income:salary", -320000))
    b.post(20260120, "", "atm", ("assets:cash", 20000), ("assets:bank", -20000))
    b.post(20260121, "", "coffee", ("expenses:food", 45), ("assets:cash", -45))
    b.post(20260203, "fx:0203", "exchange", ("assets:bank", -50000), ("fx_usd", 50000), ("fx_eur", -46085),
           ("euro:bank", 46085))
    b.post(20260210, "card:0210", "train", ("expenses:travel", 12350), ("liabilities:card", -12350))
    c.lg_reverse(9, "card:0210:rev", 20260212)
    b.post(20260214, "open:jpy", "opening", ("yen:wallet", 30000), ("opening_jpy", -30000))
    b.post(20260215, "pay:0215", "salary", ("assets:bank", 320000), ("income:salary", -320000))
    b.post(20260228, "card:pay", "card", ("liabilities:card", 8645), ("assets:bank", -8645))
    for i in range(104):
        b.post(20260301 + i % 28, "", "coffee", ("expenses:food", 350 + 25 * (i % 7)), ("assets:cash", -(350 + 25 * (i % 7))))
    c.lg_close_account("expenses:old")
    c.lg_close_period(202512)
    return b


FIXTURE = _default_book().text()


def _money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


def _day(d):
    return f"{d // 10000:04d}-{d // 100 % 100:02d}-{d % 100:02d}"


def solve(case):
    lib = oracle("ledger", case["fixtures"]["ledger"])
    c = lib.connect()
    scales, dates, out = {}, {}, []
    for name in case["stdin"].split():
        try:
            code = c.lg_account_currency(name)
        except lib.Invalid:
            out.append(f"{name}: invalid")
            continue
        except lib.NotFound:
            out.append(f"{name}: not found")
            continue
        if code not in scales:
            scales[code] = c.lg_currency_scale(code)
        scale = scales[code]
        out.append(f"{name} {code}")
        after, total, n = 0, 0, 0
        while True:
            page = c.lg_register(name, after, 100)
            for seq, amount in page:
                if seq not in dates:
                    dates[seq] = c.lg_entry_date(seq)
                total += amount
                n += 1
                out.append(f"{seq} {_day(dates[seq])} {_money(amount, scale)} {_money(total, scale)}")
            if len(page) < 100:
                break
            after = page[-1][0]
        out.append(f"lines {n} balance {_money(total, scale)}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"ledger": c._dump()}, "calls": {"ledger": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"ledger": fixture}}


def public():
    return [
        _case("liabilities:card\neuro:bank\n"),
        _case("yen:wallet\nexpenses:nope\nExpenses:food\nincome:salary\n"),
        _case("expenses:old\nassets\nfx_eur\n"),
        _case("assets:cash\n"),
        _case("assets:bank\nexpenses:travel\nassets:bank\nopening_jpy\n"),
    ]


_BAD = ["Assets", "a::b", "x" * 49, "1abc", "assets:", "assets:bank:x:y:z", "a-b"]


def hidden(rng):
    cases = []
    for n in range(40):
        b = random_book(rng, entries=rng.randint(5, 60 if n < 25 else 220))
        c = b.c
        names = sorted(c._accounts)
        if n % 3 == 0:
            busy = rng.choice([a for a in names if a.startswith("assets:")] or ["assets"])
            other = rng.choice([a for a in names if a.startswith("expenses:")] or ["expenses"])
            for i in range(rng.choice([99, 100, 101, 150, 199, 200, 230])):
                v = rng.randint(1, 5000)
                b.post(20260301 + i % 28, "", "busy", (other, v), (busy, -v))
            names.insert(0, busy)
        queries = []
        for _ in range(rng.randint(1, 8)):
            r = rng.random()
            if r < 0.75:
                queries.append(rng.choice(names[:1] * 3 + names))
            elif r < 0.88:
                queries.append(rng.choice(names) + ":nope")
            else:
                queries.append(rng.choice(_BAD))
        cases.append(_case("".join(q + "\n" for q in queries), b.text()))
    return cases
