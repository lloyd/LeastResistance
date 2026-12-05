import sys

import ledger


def parse_amount(text, scale):
    """Minor units, or None if the amount has more decimals than the scale."""
    whole, _, frac = text.partition(".")
    if len(frac) > scale:
        return None
    return int(whole) * 10**scale + int(frac.ljust(scale, "0") or "0")


def money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


class Desk:
    def __init__(self):
        self.client = ledger.connect()
        self.currency, self.scales, self.trading = {}, {}, set()

    def code_of(self, account):
        if account not in self.currency:
            self.currency[account] = self.client.@@lg_account_currency(«account»)
        code = self.currency[account]
        if code not in self.scales:
            self.scales[code] = self.client.@@lg_currency_scale(«code»)
        return code

    def trading_account(self, code):
        name = f"fx_{code.lower()}"
        if name not in self.trading:
            if not self.client.@@lg_account_exists(«name»):
                self.client.@@lg_open_account(«name, "equity", code»)
            self.trading.add(name)
        return name

    def transfer(self, key, day, src, dst, text):
        c = self.client
        try:
            return f"exists {c.@@lg_entry_by_key(«key»)}", "skipped"
        except ledger.NotFound:
            pass
        a, b = self.code_of(src), self.code_of(dst)
        amount = parse_amount(text, self.scales[a])
        if not amount:
            return "bad amount", "failed"
        got = amount
        if a != b:
            got = c.@@lg_convert(«a, b, amount»)
            if got == 0:
                return "too small", "failed"
        lines = [(src, -amount), (dst, got)]
        if a != b:
            lines[1:1] = [(self.trading_account(a), amount), (self.trading_account(b), -got)]
        draft = c.@@lg_new_draft(«"transfer"»)
        try:
            for account, v in lines:
                c.@@lg_draft_add(«draft, account, v»)
            seq = c.@@lg_post(«draft, key, int(day.replace("-", ""))»)
        except ledger.Error:
            c.@@lg_draft_discard(«draft»)
            raise
        return f"posted {seq} {money(amount, self.scales[a])} {a} -> {money(got, self.scales[b])} {b}", "posted"


def main():
    desk = Desk()
    out = []
    counts = {"posted": 0, "failed": 0, "skipped": 0}
    for line in sys.stdin.read().splitlines():
        if not line.strip():
            continue
        key, day, src, dst, text = line.split()
        try:
            msg, what = desk.transfer(key, day, src, dst, text)
        except ledger.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{key}: {msg}")
        counts[what] += 1
    out.append(f"posted {counts['posted']} failed {counts['failed']} skipped {counts['skipped']}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
