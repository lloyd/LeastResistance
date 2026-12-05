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


TRIES = 3


def solve(case):
    lib = oracle("ledger", case["fixtures"]["ledger"])
    c = lib.connect()
    out = []
    counts = {"posted": 0, "seen": 0, "failed": 0}

    def sync(fid, day, debit, credit, amount, memo):
        key = f"feed:{fid}"
        try:
            return f"seen {c.lg_entry_by_key(key)}", "seen"
        except lib.NotFound:
            pass
        draft = c.lg_new_draft(memo)
        try:
            c.lg_draft_add(draft, debit, amount)
            c.lg_draft_add(draft, credit, -amount)
            for tries in range(1, TRIES + 1):
                try:
                    return f"posted {c.lg_post(draft, key, int(day.replace('-', '')))} tries {tries}", "posted"
                except lib.Retryable:
                    pass
        except lib.Error:
            c.lg_draft_discard(draft)
            raise
        try:
            seq = c.lg_entry_by_key(key)
        except lib.NotFound:
            c.lg_draft_discard(draft)
            return "gave up", "failed"
        return f"posted {seq} tries {TRIES}", "posted"

    for line in case["stdin"].splitlines():
        fid, day, debit, credit, amount, memo = line.split()
        try:
            msg, what = sync(fid, day, debit, credit, int(amount), memo)
        except lib.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{fid}: {msg}")
        counts[what] += 1
    out.append(f"posted {counts['posted']} seen {counts['seen']} failed {counts['failed']}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"ledger": c._dump()}, "calls": {"ledger": c._calls}}


def _store():
    """The default store with an import already half done and a flaky commit path."""
    b = _default_book()
    c = b.c
    b.post(20260302, "feed:a7", "gym", ("expenses:food", 1200), ("assets:bank", -1200))
    d = c.lg_new_draft("stale")
    c.lg_draft_add(d, "expenses:food", 100)
    for n, how in ((2, "fail"), (3, "lost"), (5, "fail"), (6, "fail"), (7, "fail"), (9, "lost"), (10, "fail"),
                   (11, "fail"), (12, "lost"), (14, "lost"), (15, "lost"), (16, "lost")):
        c._faults[n] = how
    return b.text()


FIXTURE = _store()


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"ledger": fixture}}


def _feed(*rows):
    return "".join(" ".join(str(x) for x in r) + "\n" for r in rows)


def public():
    s = "assets:bank"
    return [
        _case(_feed(("r1", "2026-03-03", "expenses:food", s, 1250, "lunch"), ("r2", "2026-03-04", "expenses:rent", s, 145000, "rent"),
                    ("r1", "2026-03-05", "expenses:food", s, 1250, "lunch"), ("a7", "2026-03-06", "expenses:food", s, 1200, "gym"))),
        _case(_feed(("r1", "2026-03-03", "expenses:food", s, 1250, "lunch"), ("r2", "2026-03-04", "expenses:rent", s, 145000, "rent"),
                    ("r3", "2026-03-05", "expenses:food", s, 300, "snack"), ("r4", "2026-03-06", "expenses:travel", s, 900, "bus"),
                    ("r5", "2026-03-07", "expenses:travel", s, 900, "bus"), ("r6", "2026-03-08", "expenses:food", s, 50, "gum"),
                    ("r7", "2026-03-09", "expenses:food", s, 70, "gum"))),
        _case(_feed(("x1", "2025-12-03", "expenses:food", s, 1250, "late"), ("x2", "2026-03-04", "expenses:nope", s, 1, "nope"),
                    ("x3", "2026-03-04", "euro:bank", s, 100, "fx"), ("X4", "2026-03-05", "expenses:food", s, 1, "caps"),
                    ("x5", "2026-03-05", "expenses:food", s, 0, "zero"), ("x6", "2026-03-06", "expenses:old", s, 5, "old"),
                    ("x7", "2026-03-07", "expenses:food", s, 7, "ok"))),
        _case(_feed(*[(f"b{i}", f"2026-03-{10 + i}", "expenses:food", s, 100 + i, "bulk") for i in range(12)])),
        _case(_feed(("q1", "2026-03-03", "expenses:food", s, -400, "refund"), ("q2", "2026-03-03", "assets:cash", s, 2000, "atm"),
                    ("q3", "2026-03-04", "expenses:food", "expenses:food", 10, "self"), ("a7", "2026-03-04", "expenses:food", s, 1, "gym"),
                    ("q4", "2026-03-05", "yen:wallet", "opening_jpy", 500, "yen"))),
    ]


def hidden(rng):
    cases = []
    for n in range(50):
        b = random_book(rng, entries=rng.randint(0, 50), fx_accounts=False)
        c = b.c
        accounts = sorted(a for a, x in c._accounts.items() if not c.lg_children(a, "", 1))
        usd = [a for a in accounts if c._accounts[a].currency == "USD" and not c._accounts[a].closed]
        seen = []
        for i in range(rng.randint(0, 4)):
            fid = f"s{n}{i}"
            x, y = rng.sample(usd, 2)
            b.post(20260301 + i, f"feed:{fid}", "old", (x, 100 + i), (y, -100 - i))
            seen.append(fid)
        for _ in range(rng.choice([0, 0, 1, 3, 6, 7, 7])):
            d = c.lg_new_draft("stale")
            if rng.random() < 0.5:
                c.lg_draft_add(d, rng.choice(usd), rng.randint(1, 999))
        rows = []
        for i in range(rng.randint(1, 25)):
            fid = f"f{i}"
            r = rng.random()
            if r < 0.08 and seen:
                fid = rng.choice(seen)
            elif r < 0.14 and i:
                fid = f"f{rng.randrange(i)}"
            elif r < 0.16:
                fid = rng.choice(["F9", "x" * 40])
            debit, credit = rng.sample(usd, 2)
            if rng.random() < 0.08:
                debit = rng.choice(accounts)
            if rng.random() < 0.04:
                credit = rng.choice(["nope", "assets:none", debit])
            amount = rng.choice([rng.randint(1, 999), rng.randint(1, 10**6), -rng.randint(1, 999)])
            if rng.random() < 0.04:
                amount = rng.choice([0, 10**9 + 1])
            day = rng.choice(["2026-03-02", "2026-03-15", "2026-04-01", "2026-02-11", "2025-12-24"])
            if rng.random() < 0.03:
                day = "2026-03-32"
            memo = rng.choice(["gym", "run", "swim", "ride", "walk"]) if rng.random() < 0.97 else "Yoga"
            rows.append((fid, day, debit, credit, amount, memo))
        attempts = len(rows) * 3
        density = rng.choice([0.0, 0.1, 0.3, 0.6, 0.6, 0.9, 0.9])
        for k in range(1, attempts + 1):
            if rng.random() < density:
                c._faults[k] = rng.choice(["fail", "lost"])
        cases.append(_case(_feed(*rows), b.text()))
    return cases
