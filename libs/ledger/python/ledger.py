"""ledger: double-entry books in integer minor units. See ledger.md."""
import re

_FIXTURE = "ledger_fixture.txt"
_STATE = "ledger_state.txt"
_CODE = re.compile(r"[A-Z]{3}")
_SEG = r"[a-z][a-z0-9_]{0,15}"
_ACCOUNT = re.compile(rf"{_SEG}(?::{_SEG}){{0,3}}")
_KEY = re.compile(r"[a-z0-9][a-z0-9_.:-]{0,39}")
_MEMO = re.compile(r"[a-z0-9_.:-]{1,32}")
_TYPES = ("asset", "liability", "equity", "income", "expense")
_ACCOUNT_MAX = 48
_AMOUNT_MAX = 10**9
_RATE_MAX = 10**6
_SCALE_MAX = 4
_CURRENCIES_MAX = 16
_DRAFTS_MAX = 8
_LINES_MAX = 20
_PAGE_MAX = 100


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Unbalanced(Error):
    kind = "unbalanced"


class Closed(Error):
    kind = "closed"


class Retryable(Error):
    kind = "retryable"


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _valid_code(s):
    return isinstance(s, str) and _CODE.fullmatch(s) is not None


def _valid_account(s):
    return isinstance(s, str) and len(s) <= _ACCOUNT_MAX and _ACCOUNT.fullmatch(s) is not None


def _valid_date(d):
    return _is_int(d) and 1900 <= d // 10000 <= 2999 and 1 <= d // 100 % 100 <= 12 and 1 <= d % 100 <= 31


def _valid_period(p):
    return _is_int(p) and 1900 <= p // 100 <= 2999 and 1 <= p % 100 <= 12


def _check_code(code):
    if not _valid_code(code):
        raise Invalid(f"bad currency code {code!r}")


def _check_account(name):
    if not _valid_account(name):
        raise Invalid(f"bad account name {name!r}")


def _check_limit(limit):
    if not _is_int(limit) or not 1 <= limit <= _PAGE_MAX:
        raise Invalid(f"bad limit {limit!r}")


def _check_amount(amount):
    if not _is_int(amount) or not -_AMOUNT_MAX <= amount <= _AMOUNT_MAX:
        raise Invalid(f"bad amount {amount!r}")


def _check_post_key(key):
    if not isinstance(key, str) or (key and not _KEY.fullmatch(key)):
        raise Invalid(f"bad key {key!r}")


def _check_date(date):
    if not _valid_date(date):
        raise Invalid(f"bad date {date!r}")


def _check_period(period):
    if not _valid_period(period):
        raise Invalid(f"bad period {period!r}")


class _Account:
    def __init__(self, kind, currency, closed):
        self.kind = kind
        self.currency = currency
        self.closed = closed


class _Entry:
    def __init__(self, seq, date, key, memo, reverses, lines):
        self.seq = seq
        self.date = date
        self.key = key
        self.memo = memo
        self.reverses = reverses
        self.lines = lines


class _Draft:
    def __init__(self, memo):
        self.memo = memo
        self.lines = []


class Client:
    def __init__(self, fixture, save):
        self._currencies = {}
        self._rates = {}
        self._accounts = {}
        self._periods = set()
        self._entries = []
        self._drafts = {}
        self._faults = {}
        self._attempts = 0
        self._next = 1
        self._save_to = save
        self._calls = 0
        self._parse(fixture)

    def _parse(self, text):
        lines = None
        for raw in text.splitlines():
            f = raw.split()
            if not f:
                continue
            if f[0] == "currency":
                self._currencies[f[1]] = int(f[2])
            elif f[0] == "rate":
                self._rates[(f[1], f[2])] = (int(f[3]), int(f[4]))
            elif f[0] == "account":
                self._accounts[f[1]] = _Account(f[2], f[3], f[4] == "closed")
            elif f[0] == "period":
                self._periods.add(int(f[1]))
            elif f[0] == "entry":
                e = _Entry(int(f[1]), int(f[2]), "" if f[3] == "-" else f[3], f[4], int(f[5]), [])
                self._entries.append(e)
                lines = e.lines
            elif f[0] == "draft":
                d = _Draft(f[2])
                self._drafts[int(f[1])] = d
                lines = d.lines
            elif f[0] == "line":
                lines.append((f[1], int(f[2])))
            elif f[0] == "fault":
                self._faults[int(f[1])] = f[2]
            elif f[0] == "attempts":
                self._attempts = int(f[1])
        self._next = max([1] + [d + 1 for d in self._drafts])

    def _dump(self):
        out = []
        for code in sorted(self._currencies):
            out.append(f"currency {code} {self._currencies[code]}")
        for (b, q) in sorted(self._rates):
            num, den = self._rates[(b, q)]
            out.append(f"rate {b} {q} {num} {den}")
        for name in sorted(self._accounts):
            a = self._accounts[name]
            out.append(f"account {name} {a.kind} {a.currency} {'closed' if a.closed else 'open'}")
        for p in sorted(self._periods):
            out.append(f"period {p}")
        for e in self._entries:
            out.append(f"entry {e.seq} {e.date} {e.key or '-'} {e.memo} {e.reverses}")
            out.extend(f"line {a} {v}" for a, v in e.lines)
        for i in sorted(self._drafts):
            d = self._drafts[i]
            out.append(f"draft {i} {d.memo}")
            out.extend(f"line {a} {v}" for a, v in d.lines)
        for n in sorted(self._faults):
            out.append(f"fault {n} {self._faults[n]}")
        out.append(f"attempts {self._attempts}")
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    def _currency(self, code):
        if code not in self._currencies:
            raise NotFound(f"no currency {code}")

    def _account(self, name):
        if name not in self._accounts:
            raise NotFound(f"no account {name}")
        return self._accounts[name]

    def _draft(self, draft):
        if not _is_int(draft) or draft not in self._drafts:
            raise NotFound(f"no draft {draft!r}")
        return self._drafts[draft]

    def _entry(self, seq):
        if not _is_int(seq) or not 1 <= seq <= len(self._entries):
            raise NotFound(f"no entry {seq!r}")
        return self._entries[seq - 1]

    def _by_key(self, key):
        for e in self._entries:
            if key and e.key == key:
                return e.seq
        return 0

    def _check_as_of(self, as_of):
        if not _is_int(as_of) or not 0 <= as_of <= len(self._entries):
            raise Invalid(f"bad sequence number {as_of!r}")

    def _sum(self, as_of, match):
        return sum(v for e in self._entries[:as_of] for a, v in e.lines if match(a))

    def _commit(self, date, key, memo, reverses, lines, draft=None):
        """The step every write shares: count the attempt, apply any scripted
        fault, then append the entry. A lost reply still commits, so a retry
        with the same key finds the entry."""
        self._attempts += 1
        fault = self._faults.get(self._attempts)
        if fault == "fail":
            raise Retryable(f"attempt {self._attempts} failed")
        seq = len(self._entries) + 1
        self._entries.append(_Entry(seq, date, key, memo, reverses, list(lines)))
        if draft is not None:
            del self._drafts[draft]
        if fault == "lost":
            raise Retryable(f"attempt {self._attempts} lost its reply")
        return seq

    def @@lg_add_currency(self, «code, scale»):
        def go():
            _check_code(code)
            if not _is_int(scale) or not 0 <= scale <= _SCALE_MAX:
                raise Invalid(f"bad scale {scale!r}")
            if code in self._currencies:
                raise Conflict(f"currency {code} exists")
            if len(self._currencies) >= _CURRENCIES_MAX:
                raise Conflict("too many currencies")
            self._currencies[code] = scale
        return self._run(go)

    def @@lg_currency_scale(self, «code»):
        def go():
            _check_code(code)
            self._currency(code)
            return self._currencies[code]
        return self._run(go)

    def @@lg_currencies(self):
        return self._run(lambda: sorted(self._currencies))

    def @@lg_drop_currency(self, «code»):
        def go():
            _check_code(code)
            self._currency(code)
            if any(a.currency == code for a in self._accounts.values()):
                raise Conflict(f"currency {code} has accounts")
            if any(code in pair for pair in self._rates):
                raise Conflict(f"currency {code} has rates")
            del self._currencies[code]
        return self._run(go)

    def @@lg_set_rate(self, «base, quote, num, den»):
        def go():
            _check_code(base)
            _check_code(quote)
            if base == quote:
                raise Invalid("a rate needs two currencies")
            for v in (num, den):
                if not _is_int(v) or not 1 <= v <= _RATE_MAX:
                    raise Invalid(f"bad rate term {v!r}")
            self._currency(base)
            self._currency(quote)
            self._rates[(base, quote)] = (num, den)
        return self._run(go)

    def @@lg_rate(self, «base, quote»):
        def go():
            _check_code(base)
            _check_code(quote)
            self._currency(base)
            self._currency(quote)
            if (base, quote) not in self._rates:
                raise NotFound(f"no rate {base} {quote}")
            return self._rates[(base, quote)]
        return self._run(go)

    def @@lg_drop_rate(self, «base, quote»):
        def go():
            _check_code(base)
            _check_code(quote)
            self._currency(base)
            self._currency(quote)
            if (base, quote) not in self._rates:
                raise NotFound(f"no rate {base} {quote}")
            del self._rates[(base, quote)]
        return self._run(go)

    def @@lg_convert(self, «base, quote, amount»):
        def go():
            _check_code(base)
            _check_code(quote)
            _check_amount(amount)
            self._currency(base)
            self._currency(quote)
            if base == quote:
                return amount
            if (base, quote) not in self._rates:
                raise NotFound(f"no rate {base} {quote}")
            num, den = self._rates[(base, quote)]
            q, r = divmod(abs(amount) * num, den)
            if 2 * r > den or (2 * r == den and q % 2 == 1):
                q += 1
            return -q if amount < 0 else q
        return self._run(go)

    def @@lg_open_account(self, «name, kind, currency»):
        def go():
            _check_account(name)
            if kind not in _TYPES:
                raise Invalid(f"bad account type {kind!r}")
            _check_code(currency)
            self._currency(currency)
            parent = name.rpartition(":")[0]
            if parent:
                self._account(parent)
            if name in self._accounts:
                raise Conflict(f"account {name} exists")
            if parent:
                p = self._accounts[parent]
                if p.kind != kind or p.currency != currency:
                    raise Conflict(f"account {name} differs from its parent")
                if p.closed:
                    raise Closed(f"account {parent} is closed")
            self._accounts[name] = _Account(kind, currency, False)
        return self._run(go)

    def @@lg_account_type(self, «name»):
        def go():
            _check_account(name)
            return self._account(name).kind
        return self._run(go)

    def @@lg_account_currency(self, «name»):
        def go():
            _check_account(name)
            return self._account(name).currency
        return self._run(go)

    def @@lg_account_exists(self, «name»):
        def go():
            _check_account(name)
            return name in self._accounts
        return self._run(go)

    def @@lg_account_closed(self, «name»):
        def go():
            _check_account(name)
            return self._account(name).closed
        return self._run(go)

    def @@lg_close_account(self, «name»):
        def go():
            _check_account(name)
            a = self._account(name)
            if a.closed:
                raise Conflict(f"account {name} is already closed")
            if self._sum(len(self._entries), lambda x: x == name) != 0:
                raise Conflict(f"account {name} has a balance")
            if any(k.startswith(name + ":") and not v.closed for k, v in self._accounts.items()):
                raise Conflict(f"account {name} has open children")
            a.closed = True
        return self._run(go)

    def @@lg_reopen_account(self, «name»):
        def go():
            _check_account(name)
            a = self._account(name)
            if not a.closed:
                raise Conflict(f"account {name} is open")
            parent = name.rpartition(":")[0]
            if parent and self._accounts[parent].closed:
                raise Closed(f"account {parent} is closed")
            a.closed = False
        return self._run(go)

    def @@lg_children(self, «parent, after, limit»):
        def go():
            if parent != "":
                _check_account(parent)
            _check_limit(limit)
            if parent != "":
                self._account(parent)
            depth = parent.count(":") + 1 if parent else 0
            prefix = parent + ":" if parent else ""
            names = sorted(n for n in self._accounts
                           if n.startswith(prefix) and n.count(":") == depth and n.encode() > after.encode())
            return names[:limit]
        return self._run(go)

    def @@lg_accounts(self, «after, limit»):
        def go():
            _check_limit(limit)
            return sorted(n for n in self._accounts if n.encode() > after.encode())[:limit]
        return self._run(go)

    def @@lg_new_draft(self, «memo»):
        def go():
            if not isinstance(memo, str) or not _MEMO.fullmatch(memo):
                raise Invalid(f"bad memo {memo!r}")
            if len(self._drafts) >= _DRAFTS_MAX:
                raise Conflict("too many open drafts")
            self._drafts[self._next] = _Draft(memo)
            self._next += 1
            return self._next - 1
        return self._run(go)

    def @@lg_draft_add(self, «draft, account, amount»):
        def go():
            _check_account(account)
            _check_amount(amount)
            if amount == 0:
                raise Invalid("a line needs a nonzero amount")
            d = self._draft(draft)
            a = self._account(account)
            if a.closed:
                raise Closed(f"account {account} is closed")
            if any(x == account for x, _ in d.lines):
                raise Conflict(f"account {account} is already on the draft")
            if len(d.lines) >= _LINES_MAX:
                raise Conflict("the draft is full")
            d.lines.append((account, amount))
        return self._run(go)

    def @@lg_draft_remove(self, «draft, account»):
        def go():
            _check_account(account)
            d = self._draft(draft)
            for i, (x, _) in enumerate(d.lines):
                if x == account:
                    del d.lines[i]
                    return
            raise NotFound(f"account {account} is not on the draft")
        return self._run(go)

    def @@lg_draft_lines(self, «draft»):
        return self._run(lambda: list(self._draft(draft).lines))

    def @@lg_draft_imbalance(self, «draft, currency»):
        def go():
            _check_code(currency)
            d = self._draft(draft)
            self._currency(currency)
            return sum(v for a, v in d.lines if self._accounts[a].currency == currency)
        return self._run(go)

    def @@lg_draft_discard(self, «draft»):
        def go():
            self._draft(draft)
            del self._drafts[draft]
        return self._run(go)

    def @@lg_drafts(self):
        return self._run(lambda: sorted(self._drafts))

    def @@lg_post(self, «draft, key, date»):
        def go():
            _check_post_key(key)
            _check_date(date)
            seen = self._by_key(key)
            if seen:
                return seen
            d = self._draft(draft)
            if date // 100 in self._periods:
                raise Closed(f"period {date // 100} is closed")
            if len(d.lines) < 2:
                raise Invalid("an entry needs two lines")
            for a, _ in d.lines:
                if self._accounts[a].closed:
                    raise Closed(f"account {a} is closed")
            totals = {}
            for a, v in d.lines:
                cur = self._accounts[a].currency
                totals[cur] = totals.get(cur, 0) + v
            if any(totals.values()):
                raise Unbalanced("the lines do not sum to zero in every currency")
            return self._commit(date, key, d.memo, 0, d.lines, draft)
        return self._run(go)

    def @@lg_reverse(self, «seq, key, date»):
        def go():
            _check_post_key(key)
            _check_date(date)
            seen = self._by_key(key)
            if seen:
                return seen
            e = self._entry(seq)
            if date < e.date:
                raise Invalid("a reversal cannot predate its entry")
            if date // 100 in self._periods:
                raise Closed(f"period {date // 100} is closed")
            if any(x.reverses == e.seq for x in self._entries):
                raise Conflict(f"entry {e.seq} is already reversed")
            for a, _ in e.lines:
                if self._accounts[a].closed:
                    raise Closed(f"account {a} is closed")
            return self._commit(date, key, e.memo, e.seq, [(a, -v) for a, v in e.lines])
        return self._run(go)

    def @@lg_entry_by_key(self, «key»):
        def go():
            if not isinstance(key, str) or not _KEY.fullmatch(key):
                raise Invalid(f"bad key {key!r}")
            seq = self._by_key(key)
            if not seq:
                raise NotFound(f"no entry with key {key}")
            return seq
        return self._run(go)

    def @@lg_entry_date(self, «seq»):
        return self._run(lambda: self._entry(seq).date)

    def @@lg_entry_memo(self, «seq»):
        return self._run(lambda: self._entry(seq).memo)

    def @@lg_entry_key(self, «seq»):
        return self._run(lambda: self._entry(seq).key)

    def @@lg_entry_lines(self, «seq»):
        return self._run(lambda: list(self._entry(seq).lines))

    def @@lg_entry_reverses(self, «seq»):
        return self._run(lambda: self._entry(seq).reverses)

    def @@lg_entry_reversed_by(self, «seq»):
        def go():
            e = self._entry(seq)
            return next((x.seq for x in self._entries if x.reverses == e.seq), 0)
        return self._run(go)

    def @@lg_last_seq(self):
        return self._run(lambda: len(self._entries))

    def @@lg_entries_dated(self, «first, last, after, limit»):
        def go():
            _check_date(first)
            _check_date(last)
            if first > last:
                raise Invalid("first date after last")
            if not _is_int(after):
                raise Invalid(f"bad sequence number {after!r}")
            _check_limit(limit)
            hits = [e.seq for e in self._entries if e.seq > after and first <= e.date <= last]
            return hits[:limit]
        return self._run(go)

    def @@lg_keys(self, «prefix, after, limit»):
        def go():
            _check_limit(limit)
            hits = sorted((e.key, e.seq) for e in self._entries
                          if e.key and e.key.startswith(prefix) and e.key.encode() > after.encode())
            return hits[:limit]
        return self._run(go)

    def @@lg_balance(self, «account, as_of»):
        def go():
            _check_account(account)
            self._check_as_of(as_of)
            self._account(account)
            return self._sum(as_of, lambda a: a == account)
        return self._run(go)

    def @@lg_rollup(self, «account, as_of»):
        def go():
            _check_account(account)
            self._check_as_of(as_of)
            self._account(account)
            return self._sum(as_of, lambda a: a == account or a.startswith(account + ":"))
        return self._run(go)

    def @@lg_register(self, «account, after, limit»):
        def go():
            _check_account(account)
            if not _is_int(after):
                raise Invalid(f"bad sequence number {after!r}")
            _check_limit(limit)
            self._account(account)
            hits = [(e.seq, v) for e in self._entries if e.seq > after for a, v in e.lines if a == account]
            return hits[:limit]
        return self._run(go)

    def @@lg_close_period(self, «period»):
        def go():
            _check_period(period)
            if period in self._periods:
                raise Conflict(f"period {period} is already closed")
            self._periods.add(period)
        return self._run(go)

    def @@lg_reopen_period(self, «period»):
        def go():
            _check_period(period)
            if period not in self._periods:
                raise Conflict(f"period {period} is open")
            self._periods.discard(period)
        return self._run(go)

    def @@lg_period_closed(self, «period»):
        def go():
            _check_period(period)
            return period in self._periods
        return self._run(go)

    def @@lg_closed_periods(self, «after, limit»):
        def go():
            if not _is_int(after):
                raise Invalid(f"bad period {after!r}")
            _check_limit(limit)
            return sorted(p for p in self._periods if p > after)[:limit]
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
