import re
from math import gcd

CAP = 10**10
BASE = "USD"
ONE = 10**6
NAME = re.compile(r"[a-z][a-z0-9_]{0,15}\Z")
CUR = re.compile(r"[A-Z]{3}\Z")
AMOUNT = re.compile(r"(0|[1-9][0-9]{0,8})(?:\.([0-9]{2}))?\Z")
RATE = re.compile(r"(0|[1-9][0-9]{0,2})(?:\.([0-9]{1,6}))?\Z")
BP = re.compile(r"(0|-?[1-9][0-9]{0,3})\Z")
COUNT = re.compile(r"[1-9][0-9]{0,8}\Z")


def amount(t):
    m = AMOUNT.match(t)
    if not m:
        return None
    v = int(m.group(1)) * 100 + int(m.group(2) or 0)
    return v if v <= CAP else None


def rate(t):
    m = RATE.match(t)
    if not m:
        return None
    v = int(m.group(1)) * ONE + int((m.group(2) or "").ljust(6, "0"))
    return v if 10**4 <= v <= 10**8 else None


def rhe(n, d):
    q, r = divmod(n, d)
    if 2 * r > d or (2 * r == d and q % 2 == 1):
        q += 1
    return q


def fmt(c, plus=False):
    sign = "-" if c < 0 else ("+" if plus and c > 0 else "")
    c = abs(c)
    return f"{sign}{c // 100}.{c % 100:02d}"


class Fail(Exception):
    pass


class Acct:
    def __init__(self, cur, limit):
        self.cur, self.limit = cur, limit
        self.bal, self.frozen, self.hist = 0, False, []

    def suffix(self):
        return "" if self.cur == BASE else " " + self.cur


def solve(inp: str) -> str:
    accts, holds, rates = {}, {}, {BASE: ONE}
    out = []
    next_hold = 1

    def conv(c, a, b):
        return c if a == b else rhe(c * rates[a], rates[b])

    def avail(name):
        return accts[name].bal - sum(h[1] for h in holds.values() if h[0] == name)

    def need(name):
        if name not in accts:
            raise Fail("unknown account")
        return accts[name]

    for no, raw in enumerate(inp.split("\n")[:-1], 1):
        f = raw.split()
        if not f or f[0].startswith("#"):
            continue
        op, a = f[0], f[1:]
        try:
            bad = Fail("bad command")
            if op == "open":
                if not 1 <= len(a) <= 3 or not NAME.match(a[0]):
                    raise bad
                cur, rest = BASE, a[1:]
                if rest and CUR.match(rest[0]):
                    cur, rest = rest[0], rest[1:]
                lim = amount(rest[0]) if rest else 0
                if len(rest) > 1 or lim is None:
                    raise bad
                if a[0] in accts:
                    raise Fail("account exists")
                if cur not in rates:
                    raise Fail("unknown currency")
                accts[a[0]] = Acct(cur, lim)
            elif op == "close":
                if len(a) != 1 or not NAME.match(a[0]):
                    raise bad
                x = need(a[0])
                if x.bal != 0:
                    raise Fail("balance not zero")
                if any(h[0] == a[0] for h in holds.values()):
                    raise Fail("holds pending")
                del accts[a[0]]
            elif op in ("deposit", "withdraw", "hold"):
                if len(a) != 2 or not NAME.match(a[0]) or not amount(a[1]):
                    raise bad
                x, amt = need(a[0]), amount(a[1])
                if x.frozen:
                    raise Fail("account frozen")
                if op == "deposit":
                    if x.bal + amt > CAP:
                        raise Fail("limit exceeded")
                    x.bal += amt
                    x.hist.append((no, op, amt))
                else:
                    if avail(a[0]) - amt < -x.limit:
                        raise Fail("insufficient funds")
                    if op == "withdraw":
                        x.bal -= amt
                        x.hist.append((no, op, -amt))
                    else:
                        holds[next_hold] = (a[0], amt)
                        out.append(f"hold {next_hold}")
                        next_hold += 1
            elif op == "transfer":
                if len(a) != 3 or not NAME.match(a[0]) or not NAME.match(a[1]) or not amount(a[2]):
                    raise bad
                x, y, amt = need(a[0]), need(a[1]), amount(a[2])
                if a[0] == a[1]:
                    raise Fail("same account")
                if x.frozen or y.frozen:
                    raise Fail("account frozen")
                if avail(a[0]) - amt < -x.limit:
                    raise Fail("insufficient funds")
                got = conv(amt, x.cur, y.cur)
                if got == 0:
                    raise Fail("amount too small")
                if y.bal + got > CAP:
                    raise Fail("limit exceeded")
                x.bal -= amt
                y.bal += got
                x.hist.append((no, op, -amt))
                y.hist.append((no, op, got))
            elif op == "split":
                if not 3 <= len(a) <= 12 or not all(NAME.match(t) for t in a[:1] + a[2:]) or not amount(a[1]):
                    raise bad
                src, amt, tos = a[0], amount(a[1]), a[2:]
                x = need(src)
                ys = [need(t) for t in tos]
                if src in tos:
                    raise Fail("same account")
                if len(set(tos)) != len(tos):
                    raise Fail("duplicate account")
                if x.frozen or any(y.frozen for y in ys):
                    raise Fail("account frozen")
                if avail(src) - amt < -x.limit:
                    raise Fail("insufficient funds")
                n = len(tos)
                shares = [amt // n + (1 if i < amt % n else 0) for i in range(n)]
                got = [conv(s, x.cur, y.cur) for s, y in zip(shares, ys)]
                if min(got) == 0:
                    raise Fail("amount too small")
                if any(y.bal + g > CAP for y, g in zip(ys, got)):
                    raise Fail("limit exceeded")
                x.bal -= amt
                x.hist.append((no, op, -amt))
                for y, g in zip(ys, got):
                    y.bal += g
                    y.hist.append((no, op, g))
            elif op == "interest":
                if len(a) != 2 or not NAME.match(a[0]) or not BP.match(a[1]) or abs(int(a[1])) > 1000:
                    raise bad
                x = need(a[0])
                if x.frozen:
                    raise Fail("account frozen")
                d = rhe(x.bal * int(a[1]), 10000)
                if abs(x.bal + d) > CAP:
                    raise Fail("limit exceeded")
                x.bal += d
                if d:
                    x.hist.append((no, op, d))
                out.append(f"interest {a[0]} {fmt(d, True)}{x.suffix()}")
            elif op in ("release", "capture"):
                if len(a) != 1 or not COUNT.match(a[0]):
                    raise bad
                hid = int(a[0])
                if hid not in holds:
                    raise Fail("unknown hold")
                name, amt = holds[hid]
                if op == "capture":
                    x = accts[name]
                    if x.frozen:
                        raise Fail("account frozen")
                    if x.bal - amt < -CAP:
                        raise Fail("limit exceeded")
                    x.bal -= amt
                    x.hist.append((no, op, -amt))
                del holds[hid]
            elif op in ("freeze", "unfreeze"):
                if len(a) != 1 or not NAME.match(a[0]):
                    raise bad
                need(a[0]).frozen = op == "freeze"
            elif op == "show":
                if len(a) != 1 or not NAME.match(a[0]):
                    raise bad
                x = need(a[0])
                nh = sum(1 for h in holds.values() if h[0] == a[0])
                out.append(f"{a[0]} balance={fmt(x.bal)} available={fmt(avail(a[0]))} limit={fmt(x.limit)}"
                           f" holds={nh}{' frozen' if x.frozen else ''}{x.suffix()}")
            elif op == "history":
                if len(a) != 2 or not NAME.match(a[0]) or not COUNT.match(a[1]):
                    raise bad
                x = need(a[0])
                if not x.hist:
                    out.append(f"{a[0]} no history")
                for hno, kind, amt in x.hist[::-1][:int(a[1])]:
                    out.append(f"{a[0]} {hno} {kind} {fmt(amt, True)}{x.suffix()}")
            elif op == "rate":
                if len(a) != 2 or not CUR.match(a[0]) or rate(a[1]) is None:
                    raise bad
                if a[0] == BASE:
                    raise Fail("base currency")
                rates[a[0]] = rate(a[1])
            elif op == "report":
                if len(a) != 1 or not CUR.match(a[0]):
                    raise bad
                if a[0] not in rates:
                    raise Fail("unknown currency")
                total = sum(conv(x.bal, x.cur, a[0]) for x in accts.values())
                out.append(f"report {a[0]} {fmt(total)}")
            else:
                raise bad
        except Fail as e:
            out.append(f"error {no}: {e}")
    for name in sorted(accts):
        out.append(f"{name} {fmt(accts[name].bal)}{accts[name].suffix()}")
    out.append(f"total {fmt(sum(conv(x.bal, x.cur, BASE) for x in accts.values()))}")
    return "".join(s + "\n" for s in out)


NAMES = ["alice", "bob", "carol", "dave", "erin", "frank", "grace", "heidi", "ivan", "judy_2"]
CURS = ["EUR", "GBP", "CHF", "JPY", "AUD", "SEK"]


def money(c):
    return f"{c // 100}.{c % 100:02d}" if c % 100 or c < 100 or c % 7 else str(c // 100)


def rand_amount(rng, big):
    r = rng.random()
    if big and r < 0.3:
        return rng.randint(10**8, CAP)
    if r < 0.6:
        return rng.randint(1, 20000)
    if r < 0.9:
        return rng.randint(1, 10**7)
    return rng.choice([1, 2, 3, 99, 100, 101, 50, CAP])


def rand_rate(rng):
    r = rng.random()
    if r < 0.4:
        v = rng.randint(10**4, 10**8)
    elif r < 0.8:
        v = rng.randint(5 * 10**5, 2 * 10**6)
    else:
        v = rng.choice([10**4, 10**8, 10**6, 2 * 10**6, 5 * 10**5, 1250000, 333333])
    s = f"{v // ONE}.{v % ONE:06d}".rstrip("0")
    return s + "0" if s.endswith(".") else s


def tie(rng, rate_from, target):
    """An amount whose conversion lands exactly halfway between two cents."""
    g = gcd(rate_from, target)
    half = target // 2
    if target % 2 or half % g:
        return None
    m = target // g
    c0 = (half // g) * pow(rate_from // g, -1, m) % m if m > 1 else 0
    lo = max(1, -(-(2**53 + 1) // rate_from))
    hi = min(CAP, (CAP * target) // max(rate_from, 1) // 2)
    if lo > hi:
        return None
    k = rng.randint((lo - c0 + m - 1) // m, max((lo - c0 + m - 1) // m, (hi - c0) // m))
    c = c0 + k * m
    return c if lo <= c <= hi else None


def rand_script(rng, n, multi, big=False):
    names = rng.sample(NAMES, rng.randint(2, len(NAMES)))
    curs = rng.sample(CURS, rng.randint(1, 4)) if multi else []
    lines, holds = [], 1

    def nm():
        return rng.choice(names) if rng.random() < 0.95 else rng.choice(["zed", "Bob", "x" * 17, "9a"])

    def amt():
        return money(rand_amount(rng, big))

    def cur():
        return rng.choice(curs + [BASE]) if rng.random() < 0.9 else rng.choice(["XYZ", "usd", "EURO"])

    if multi:
        for c in curs:
            if rng.random() < 0.85:
                lines.append(f"rate {c} {rand_rate(rng)}")
    for name in names:
        if rng.random() < 0.8:
            parts = ["open", name]
            if multi and rng.random() < 0.7:
                parts.append(cur())
            if rng.random() < 0.4:
                parts.append(money(rng.choice([0, rng.randint(1, 100000), rng.randint(1, CAP)])))
            lines.append(" ".join(parts))
    while len(lines) < n:
        r = rng.random()
        if r < 0.14:
            lines.append(f"deposit {nm()} {amt()}")
        elif r < 0.22:
            lines.append(f"withdraw {nm()} {amt()}")
        elif r < 0.40:
            lines.append(f"transfer {nm()} {nm()} {amt()}")
        elif r < 0.46:
            k = rng.randint(1, 4)
            lines.append(f"split {nm()} {amt()} " + " ".join(nm() for _ in range(k)))
        elif r < 0.52:
            bp = rng.choice([rng.randint(-1000, 1000), rng.randint(-50, 50), 5000, -0, 1])
            lines.append(f"interest {nm()} {bp}")
        elif r < 0.58:
            lines.append(f"hold {nm()} {amt()}")
        elif r < 0.63:
            lines.append(f"{rng.choice(['release', 'capture'])} {rng.randint(1, holds + 1)}")
            holds += 1
        elif r < 0.66:
            lines.append(f"{rng.choice(['freeze', 'unfreeze', 'unfreeze'])} {nm()}")
        elif r < 0.71:
            lines.append(f"show {nm()}")
        elif r < 0.75:
            lines.append(f"history {nm()} {rng.choice([1, 2, 3, 5, 100])}")
        elif r < 0.78:
            lines.append(f"close {nm()}")
        elif r < 0.81:
            parts = ["open", nm()]
            if multi and rng.random() < 0.6:
                parts.append(cur())
            if rng.random() < 0.3:
                parts.append(amt())
            lines.append(" ".join(parts))
        elif r < 0.83:
            lines.append(rng.choice(["", "# note", "  deposit  alice   1.00  ", "deposit alice", "deposit alice 1.5",
                                     "deposit alice -1.00", "nop", "interest alice 1001", "interest alice -0",
                                     "split alice 1.00", "history alice 0", "open alice USD 1 2",
                                     "withdraw alice 0.00", "deposit alice 01.00", "release x"]))
        elif multi and r < 0.90:
            lines.append(f"rate {cur()} {rand_rate(rng) if rng.random() < 0.9 else rng.choice(['0.001', '101', '1.0000001', '0'])}")
        elif multi and r < 0.94:
            lines.append(f"report {cur()}")
        elif multi and big and r < 0.99:
            lines.extend(crafted(rng, names, curs))
        else:
            lines.append(f"deposit {nm()} {amt()}")
    return "".join(s + "\n" for s in lines)


def crafted(rng, names, curs):
    """Conversions of products beyond 2^53 that tie exactly at half a cent."""
    if len(curs) < 2:
        return []
    a, b = rng.sample(curs, 2)
    for _ in range(50):
        if rng.random() < 0.5:
            target = rng.randrange(5 * 10**7, 10**8, 2)
            rf = rng.randint(target // 2, target)
            c = tie(rng, rf, target)
            if c:
                x, y = rng.sample(names, 2)
                fr = f"{rf // ONE}.{rf % ONE:06d}"
                to = f"{target // ONE}.{target % ONE:06d}"
                return [f"open {x} {a}", f"open {y} {b}", f"rate {a} {fr}", f"rate {b} {to}",
                        f"unfreeze {x}", f"unfreeze {y}", f"deposit {x} {money(c)}", f"transfer {x} {y} {money(c)}",
                        f"show {y}", f"history {y} 1"]
        else:
            rf = rng.randrange(10**6 + 1, 10**8, 2)
            if rf % 5 == 0:
                continue
            c = tie(rng, rf, ONE)
            if c:
                x = rng.choice(names)
                fr = f"{rf // ONE}.{rf % ONE:06d}"
                return [f"rate {a} {fr}", f"open {x} {a} {money(CAP)}", f"unfreeze {x}", f"withdraw {x} {money(c)}",
                        f"report USD", f"report {a}", f"report {b}", f"deposit {x} {money(c)}"]
    return []


EX1 = """open alice 50.00
open bob
deposit alice 100.00
withdraw alice 160.00
transfer alice bob 30.25
hold alice 100.00
interest alice -125
show alice
split bob 0.03 alice carol
open carol
split bob 0.05 alice carol
history alice 3
capture 1
close bob
withdraw bob 30.20
close bob
"""

EX2 = """rate EUR 1.25
open alice
open bruno EUR 10
deposit alice 99.99
transfer alice bruno 10.01
interest bruno 50
show bruno
rate EUR 0.8
report EUR
report GBP
"""

EX3 = """rate USD 1.0
open kim JPY
rate JPY 0.01
open kim JPY
open lee CHF
rate CHF 0.909091
open lee CHF
deposit kim 1.00
transfer kim lee 0.45
transfer kim lee 0.55
split kim 0.10 lee lee
rate CHF 100
transfer lee kim 0.01
history lee 5
"""


def public():
    return [EX1, EX2, EX3, rand_script(__import__("random").Random(4), 40, False),
            rand_script(__import__("random").Random(5), 50, True)]


def hidden(rng):
    cases = []
    for i in range(18):
        cases.append(rand_script(rng, rng.randint(20, 120), False, big=i % 3 == 0))
    for i in range(36):
        cases.append(rand_script(rng, rng.randint(20, 150), True, big=i % 2 == 0))
    cases.append(rand_script(rng, 20000, False, big=True))
    cases.append(rand_script(rng, 20000, True, big=True))
    return cases
