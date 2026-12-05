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


def _parse_amount(text, scale):
    """Minor units of a decimal amount, or None if it has more decimals than the scale allows."""
    neg = text.startswith("-")
    whole, _, frac = text.lstrip("-").partition(".")
    if len(frac) > scale:
        return None
    v = int(whole) * 10**scale + int(frac.ljust(scale, "0") or "0")
    return -v if neg else v


def _money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


def solve(case):
    lib = oracle("ledger", case["fixtures"]["ledger"])
    c = lib.connect()
    currency, scales, trading, out = {}, {}, set(), []
    counts = {"posted": 0, "failed": 0, "skipped": 0}

    def code_of(account):
        if account not in currency:
            currency[account] = c.lg_account_currency(account)
        code = currency[account]
        if code not in scales:
            scales[code] = c.lg_currency_scale(code)
        return code

    def ensure(code):
        name = f"fx_{code.lower()}"
        if name not in trading:
            if not c.lg_account_exists(name):
                c.lg_open_account(name, "equity", code)
            trading.add(name)
        return name

    def transfer(key, day, src, dst, text):
        try:
            return f"exists {c.lg_entry_by_key(key)}", "skipped"
        except lib.NotFound:
            pass
        a, b = code_of(src), code_of(dst)
        amount = _parse_amount(text, scales[a])
        if amount is None or amount <= 0:
            return "bad amount", "failed"
        got = amount
        if a != b:
            got = c.lg_convert(a, b, amount)
            if got == 0:
                return "too small", "failed"
        lines = [(src, -amount), (dst, got)]
        if a != b:
            lines[1:1] = [(ensure(a), amount), (ensure(b), -got)]
        draft = c.lg_new_draft("transfer")
        try:
            for account, v in lines:
                c.lg_draft_add(draft, account, v)
            seq = c.lg_post(draft, key, int(day.replace("-", "")))
        except lib.Error:
            c.lg_draft_discard(draft)
            raise
        return f"posted {seq} {_money(amount, scales[a])} {a} -> {_money(got, scales[b])} {b}", "posted"

    for line in case["stdin"].splitlines():
        key, day, src, dst, text = line.split()
        try:
            msg, what = transfer(key, day, src, dst, text)
        except lib.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{key}: {msg}")
        counts[what] += 1
    out.append(f"posted {counts['posted']} failed {counts['failed']} skipped {counts['skipped']}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"ledger": c._dump()}, "calls": {"ledger": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"ledger": fixture}}


def public():
    return [
        _case("t1 2026-03-02 assets:bank euro:bank 100\nt2 2026-03-02 euro:bank assets:cash 0.5\nfx:0203 2026-03-03 assets:bank euro:bank 1\n"),
        _case("t3 2026-03-04 assets:bank yen:wallet 25.60\nt4 2026-03-04 yen:wallet assets:bank 1\nt5 2026-03-05 yen:wallet euro:bank 100\n"),
        _case("t6 2026-03-06 assets:bank assets:cash 40.5\nt7 2026-03-06 assets:bank assets:cash 40.555\n"
              "t8 2025-12-06 assets:bank assets:cash 1\nt9 2026-03-07 assets:bank assets:nope 1\nt10 2026-03-07 assets:cash assets:cash 1\n"),
        _case("".join(f"m{i} 2026-03-{1 + i:02d} {a} {b} {v}\n" for i, (a, b, v) in enumerate([
            ("euro:bank", "assets:bank", "1.00"), ("euro:bank", "assets:bank", "3"), ("assets:bank", "euro:bank", "0.05"),
            ("assets:bank", "euro:bank", "0.06"), ("assets:bank", "yen:wallet", "0.08"), ("assets:bank", "yen:wallet", "0.24"),
            ("yen:wallet", "assets:bank", "3"), ("assets:bank", "expenses:old", "1"), ("assets:bank", "euro:bank", "0")]))),
        _case("t11 2026-03-08 assets:bank euro:bank 2500\nt11 2026-03-09 assets:bank euro:bank 2500\nt12 2026-03-10 Assets euro:bank 1\n"
              "T13 2026-03-10 assets:bank euro:bank 1\nt14 2026-03-11 euro:bank opening_eur 12.34\n"),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        b = random_book(rng, entries=rng.randint(0, 60), extra_currencies=rng.randint(1, 4), fx_accounts=False)
        c = b.c
        for code in sorted(c._currencies):
            if rng.random() < 0.4:
                c.lg_open_account(f"fx_{code.lower()}", "equity", code)
        codes = sorted(c._currencies)
        for _ in range(rng.randint(0, 2)):
            base, quote = rng.sample(codes, 2)
            c.lg_set_rate(base, quote, 1, rng.randint(3, 300))
        accounts = sorted(a for a, x in c._accounts.items() if x.kind in ("asset", "liability") or rng.random() < 0.1)
        keys = [e.key for e in c._entries if e.key]
        lines = []
        for i in range(rng.randint(1, 30 if n < 30 else 120)):
            key = f"x:{n}:{i}"
            r = rng.random()
            if r < 0.06 and keys:
                key = rng.choice(keys)
            elif r < 0.1 and i:
                key = f"x:{n}:{rng.randrange(i)}"
            elif r < 0.12:
                key = rng.choice(["Bad", "-k"])
            src, dst = rng.sample(accounts, 2) if rng.random() < 0.97 else (accounts[0], accounts[0])
            if rng.random() < 0.04:
                dst = rng.choice(["nope", "assets:none", "Up"])
            scale = c._currencies[c._accounts[src].currency]
            v = rng.choice([rng.randint(1, 50), rng.randint(1, 500), rng.randint(1, 10**5), rng.randint(10**5, 10**8)])
            if rng.random() < 0.04:
                v = 0
            text = str(v // 10**scale) + (f".{v % 10**scale:0{scale}d}" if scale else "")
            if rng.random() < 0.05:
                text += "1"
            day = rng.choice(["2026-03-02", "2026-03-15", "2026-04-01", "2025-11-20", "2026-02-30"])
            lines.append(f"{key} {day} {src} {dst} {text}")
        cases.append(_case("".join(x + "\n" for x in lines), b.text()))
    return cases
