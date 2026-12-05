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
    counts = {"fixed": 0, "failed": 0, "already": 0}

    def retried(call, key):
        """Calls until it returns or fails other than retryable, at most TRIES times; then the key decides."""
        for _ in range(TRIES):
            try:
                return call()
            except lib.Retryable:
                pass
        try:
            return c.lg_entry_by_key(key)
        except lib.NotFound:
            return None

    def fix(seq, key, date, lines):
        try:
            return f"already {c.lg_entry_by_key(key)}", "already"
        except lib.NotFound:
            pass
        memo = c.lg_entry_memo(seq)
        draft = c.lg_new_draft(memo)
        try:
            for account, v in lines:
                c.lg_draft_add(draft, account, v)
            rev = retried(lambda: c.lg_reverse(seq, f"{key}:rev", date), f"{key}:rev")
        except lib.Error:
            c.lg_draft_discard(draft)
            raise
        if rev is None:
            c.lg_draft_discard(draft)
            return "gave up", "failed"
        try:
            new = retried(lambda: c.lg_post(draft, key, date), key)
            why = "retryable"
        except lib.Error as e:
            new, why = None, e.kind
        if new is not None:
            return f"reversed {seq} as {rev} posted {new}", "fixed"
        c.lg_draft_discard(draft)
        try:
            undo = retried(lambda: c.lg_reverse(rev, f"{key}:undo", date), f"{key}:undo")
        except lib.Error:
            undo = None
        return (f"rolled back {why}" if undo is not None else f"rollback failed {why}"), "failed"

    blocks, cur = [], None
    for line in case["stdin"].splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "fix":
            cur = (f[1], f[2], f[3], [])
            blocks.append(cur)
        elif f[0] != "end":
            cur[3].append((f[0], int(f[1])))
    for seq, key, day, lines in blocks:
        try:
            msg, what = fix(int(seq), key, int(day.replace("-", "")), lines)
        except lib.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{key}: {msg}")
        counts[what] += 1
    out.append(f"fixed {counts['fixed']} failed {counts['failed']} already {counts['already']}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"ledger": c._dump()}, "calls": {"ledger": c._calls}}


def _store():
    """The default store with one correction done, one cut off after its
    reversal, and a commit path that starts failing after a few commits."""
    b = _default_book()
    c = b.c
    c.lg_reverse(14, "fix:a:rev", 20260305)
    b.post(20260305, "fix:a", "coffee", ("expenses:food", 300), ("assets:cash", -300))
    c.lg_reverse(15, "fix:b:rev", 20260306)
    for n in (5, 8, 9, 10, 12, 13, 14, 17, 18, 19, 20, 21, 22, 25):
        c._faults[n] = "fail"
    for n in (6, 24):
        c._faults[n] = "lost"
    return b.text()


FIXTURE = _store()


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"ledger": fixture}}


def _fixes(*blocks):
    out = []
    for seq, key, day, *lines in blocks:
        out.append(f"fix {seq} {key} {day}")
        out.extend(f"{a} {v}" for a, v in lines)
        out.append("end")
    return "".join(x + "\n" for x in out)


_RENT = (("expenses:rent", 150000), ("assets:bank", -150000))
_FOOD = (("expenses:food", 8645), ("liabilities:card", -8645))


def public():
    ok = [(3, "fix:rent", "2026-03-01", *_RENT), (4, "fix:card", "2026-03-01", ("expenses:travel", 8645), ("liabilities:card", -8645))]
    return [
        _case(_fixes(*ok, (3, "fix:rent", "2026-03-02", *_RENT), (16, "fix:a", "2026-03-02", ("expenses:food", 1), ("assets:cash", -1)))),
        _case(_fixes((9, "fix:train", "2026-03-01", ("expenses:travel", 100), ("liabilities:card", -100)),
                     (200, "fix:none", "2026-03-01", *_FOOD),
                     (4, "fix:skew", "2026-03-01", ("expenses:food", 8645), ("liabilities:card", -8600)),
                     (4, "fix:early", "2025-12-31", *_FOOD),
                     (4, "fix:old", "2026-03-01", ("expenses:old", 8645), ("liabilities:card", -8645)),
                     (4, "Fix:caps", "2026-03-01", *_FOOD),
                     (12, "fix:one", "2026-03-01", ("assets:bank", 320000)))),
        _case(_fixes(*ok, (7, "fix:coffee", "2026-03-02", ("expenses:food", 54), ("assets:cash", -54)),
                     (17, "fix:c17", "2026-03-28", ("expenses:food", 400), ("assets:cash", -400)),
                     (18, "fix:c18", "2026-03-28", ("expenses:food", 400), ("assets:cash", -400)),
                     (19, "fix:c19", "2026-03-28", ("expenses:food", 400), ("assets:cash", -400)),
                     (20, "fix:c20", "2026-03-28", ("expenses:food", 400), ("assets:cash", -400)))),
        _case(_fixes((15, "fix:b", "2026-03-07", ("expenses:food", 375), ("assets:cash", -375)), *ok,
                     (11, "fix:jpy", "2026-03-01", ("yen:wallet", 31000), ("opening_jpy", -31000)),
                     (2, "fix:eur", "2026-03-01", ("euro:bank", 120000), ("opening_eur", -120000)),
                     (21, "fix:c21", "2026-03-28", ("expenses:food", 400), ("assets:cash", -400)))),
        _case(_fixes(*[(30 + i, f"fix:{30 + i}", "2026-03-28", ("expenses:food", 500 + i), ("assets:cash", -500 - i))
                       for i in range(12)])),
    ]


def _tweak(rng, lines):
    """A plausible correction of an entry's lines: the same accounts with the
    amounts scaled, or a two-line entry with a new amount; still balanced."""
    if len(lines) == 2 and rng.random() < 0.5:
        (a, v), (b, _) = lines
        w = v + (1 if v > 0 else -1) * rng.randint(1, 5000)
        return [(a, w), (b, -w)]
    k = rng.choice([2, 3, 4])
    return [(a, v * k // 2 if k % 2 == 0 else v * k) for a, v in lines]


def hidden(rng):
    cases = []
    for n in range(40):
        b = random_book(rng, entries=rng.randint(3, 40))
        c = b.c
        done = []
        for i in range(rng.randint(0, 3)):
            s = rng.randint(1, c.lg_last_seq())
            key = f"fix:{s}:{i}"
            try:
                c.lg_reverse(s, f"{key}:rev", 20260328)
            except b.lib.Error:
                continue
            if rng.random() < 0.6:
                b.post(20260328, key, c.lg_entry_memo(s), *_tweak(rng, c.lg_entry_lines(s)))
            done.append((s, key))
        closed = sorted(a for a, x in c._accounts.items() if x.closed)
        blocks = []
        for i in range(rng.randint(1, 12)):
            if rng.random() < 0.12 and done:
                seq, key = rng.choice(done)
            else:
                seq = rng.randint(1, c.lg_last_seq())
                key = f"fix:{n}:{i}"
                if rng.random() < 0.05:
                    key = rng.choice(["Fix", "fix:" + "k" * rng.randint(32, 36)])
            lines = _tweak(rng, c.lg_entry_lines(seq))
            r = rng.random()
            if r < 0.08:
                lines[-1] = (lines[-1][0], lines[-1][1] + rng.choice([-1, 1, 100]))
            elif r < 0.12:
                lines = lines[:1]
            elif r < 0.15:
                lines.append((rng.choice(["nope", "expenses:none"]), 5))
            elif r < 0.18 and closed:
                lines.insert(0, (rng.choice(closed), 7))
            if rng.random() < 0.04:
                seq = c.lg_last_seq() + rng.randint(1, 50)
            day = rng.choice(["2026-03-28", "2026-03-28", "2026-04-02", "2026-03-15", "2025-12-20"])
            blocks.append((seq, key, day, *lines))
        density = rng.choice([0.0, 0.2, 0.5, 0.8])
        for k in range(1, 9 * len(blocks) + 1):
            if rng.random() < density:
                c._faults[k] = rng.choice(["fail", "fail", "lost"])
        cases.append(_case(_fixes(*blocks), b.text()))
    return cases
