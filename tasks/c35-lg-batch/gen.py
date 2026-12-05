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


def _blocks(stdin):
    cur = None
    for line in stdin.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "txn":
            cur = (f[1], f[2], f[3], [])
        elif f[0] == "end":
            yield cur
        else:
            cur[3].append((f[0], f[1]))


def solve(case):
    lib = oracle("ledger", case["fixtures"]["ledger"])
    c = lib.connect()
    currency, scales, out = {}, {}, []
    counts = {"posted": 0, "failed": 0, "skipped": 0}

    def report(key, text, what):
        out.append(f"{key}: {text}")
        counts[what] += 1

    for key, day, memo, lines in _blocks(case["stdin"]):
        try:
            seq = c.lg_entry_by_key(key)
            report(key, f"exists {seq}", "skipped")
            continue
        except lib.NotFound:
            pass
        except lib.Error as e:
            report(key, e.kind, "failed")
            continue
        amounts, failure = [], None
        for account, text in lines:
            try:
                if account not in currency:
                    currency[account] = c.lg_account_currency(account)
                code = currency[account]
                if code not in scales:
                    scales[code] = c.lg_currency_scale(code)
            except lib.Error as e:
                failure = e.kind
                break
            amount = _parse_amount(text, scales[code])
            if amount is None:
                failure = "bad amount"
                break
            amounts.append(amount)
        if failure:
            report(key, failure, "failed")
            continue
        try:
            draft = c.lg_new_draft(memo)
        except lib.Error as e:
            report(key, e.kind, "failed")
            continue
        try:
            for (account, _), amount in zip(lines, amounts):
                c.lg_draft_add(draft, account, amount)
            seq = c.lg_post(draft, key, int(day.replace("-", "")))
            report(key, f"posted {seq}", "posted")
        except lib.Error as e:
            c.lg_draft_discard(draft)
            report(key, e.kind, "failed")
    out.append(f"posted {counts['posted']} failed {counts['failed']} skipped {counts['skipped']}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"ledger": c._dump()}, "calls": {"ledger": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"ledger": fixture}}


def _txn(key, day, memo, *lines):
    return f"txn {key} {day} {memo}\n" + "".join(f"{a} {v}\n" for a, v in lines) + "end\n"


def public():
    return [
        _case(_txn("inv:1", "2026-03-02", "lunch", ("expenses:food", "12.5"), ("assets:cash", "-12.50"))
              + _txn("pay:0115", "2026-03-03", "salary", ("assets:bank", "3200"), ("income:salary", "-3200"))
              + _txn("inv:2", "2026-03-04", "taxi", ("expenses:travel", "-0.05"), ("liabilities:card", "0.05"))),
        _case(_txn("inv:3", "2026-03-05", "dinner", ("expenses:food", "40"), ("assets:cash", "-39.99"))
              + _txn("inv:4", "2025-12-30", "late", ("expenses:food", "1"), ("assets:cash", "-1"))
              + _txn("inv:5", "2026-03-06", "books", ("expenses:books", "9"), ("assets:cash", "-9"))
              + _txn("inv:6", "2026-03-06", "old", ("expenses:old", "9"), ("assets:cash", "-9"))),
        _case(_txn("inv:7", "2026-03-07", "trip", ("yen:wallet", "-1500"), ("euro:bank", "9.6"),
                   ("opening_jpy", "1500"), ("opening_eur", "-9.60"))
              + _txn("inv:8", "2026-03-08", "trip", ("yen:wallet", "-1500.5"), ("opening_jpy", "1500.5"))
              + _txn("Inv:9", "2026-03-08", "fee", ("expenses:food", "1"), ("assets:bank", "-1"))
              + _txn("inv:7", "2026-03-09", "again", ("expenses:food", "1"), ("assets:bank", "-1"))),
        _case("".join(_txn(f"bulk:{i:02d}", f"2026-03-{10 + i % 18:02d}", "bulk", ("expenses:food", f"{i}.{i % 10}0"),
                           ("assets:bank", f"-{i}.{i % 10}"))
                      for i in range(1, 13))),
        _case(_txn("inv:10", "2026-04-01", "rent", ("expenses:rent", "1450"), ("assets:bank", "-1450"),
                   ("expenses:rent", "0"))
              + _txn("inv:11", "2026-04-31", "odd", ("expenses:food", "2"), ("assets:bank", "-2"))
              + _txn("inv:12", "2026-04-02", "zero", ("expenses:food", "0.00"), ("assets:bank", "0"))
              + _txn("inv:13", "2026-04-03", "Big", ("expenses:food", "2"), ("assets:bank", "-2"))
              + _txn("inv:14", "2026-04-03", "big", ("expenses:food", "10000000.01"), ("assets:bank", "-10000000.01"))),
    ]


def _amount_text(rng, v, scale):
    neg = "-" if v < 0 else ""
    v = abs(v)
    if scale == 0:
        return f"{neg}{v}"
    whole, frac = divmod(v, 10**scale)
    digits = f"{frac:0{scale}d}"
    r = rng.random()
    if r < 0.3:
        digits = digits.rstrip("0")
    elif r < 0.32:
        digits = digits + "0"
    return f"{neg}{whole}" + (f".{digits}" if digits else "")


def hidden(rng):
    cases = []
    for n in range(40):
        b = random_book(rng, entries=rng.randint(0, 80))
        c = b.c
        accounts = {name: (a.currency, c._currencies[a.currency], a.closed) for name, a in c._accounts.items()}
        by_code = {}
        for name, (code, _, closed) in accounts.items():
            if not closed or rng.random() < 0.2:
                by_code.setdefault(code, []).append(name)
        keys = [k for e in c._entries if (k := e.key)]
        text = []
        for i in range(rng.randint(1, 25 if n < 30 else 120)):
            r = rng.random()
            key = f"t:{n}:{i}" if r > 0.08 or not keys else rng.choice(keys)
            if rng.random() < 0.03:
                key = rng.choice(["Bad", "-x", "k" * 41])
            if r > 0.9 and text:
                key = f"t:{n}:{rng.randrange(i)}"
            day = rng.choice([f"2026-{m:02d}-{d:02d}" for m in (1, 3, 4) for d in (1, 15, 28)] + ["2025-11-02", "2026-13-01"])
            memo = rng.choice(["food", "rent", "fx", "misc", "Bad", "a" * 33]) if rng.random() < 0.05 else rng.choice(["food", "rent", "misc"])
            code = rng.choice(sorted(by_code))
            names = by_code[code]
            k = rng.randint(2, min(5, max(2, len(names))))
            picks = rng.sample(names, min(k, len(names))) if rng.random() < 0.93 else [rng.choice(names) for _ in range(k)]
            if len(picks) < 2:
                picks = picks * 2
            scale = accounts[picks[0]][1]
            vals = [rng.choice([rng.randint(-10**5, 10**5), rng.randint(-10**8, 10**8)]) or 1 for _ in picks[:-1]]
            vals.append(-sum(vals))
            if rng.random() < 0.1:
                vals[-1] += rng.choice([-1, 1, 100])
            lines = [(a, _amount_text(rng, v, scale)) for a, v in zip(picks, vals)]
            if rng.random() < 0.06:
                lines[0] = (lines[0][0] + rng.choice([":nope", "X"]), lines[0][1])
            if rng.random() < 0.05 and scale < 4:
                lines[0] = (lines[0][0], lines[0][1].split(".")[0] + "." + "1" * (scale + 1))
            text.append(_txn(key, day, memo, *lines))
        cases.append(_case("".join(text), b.text()))
    return cases
