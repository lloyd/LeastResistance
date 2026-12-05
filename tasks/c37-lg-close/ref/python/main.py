import sys

import ledger

RETAINED = "equity:retained"


def money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


def last_day(period):
    y, m = divmod(period, 100)
    if m == 2:
        return 29 if y % 4 == 0 and (y % 100 != 0 or y % 400 == 0) else 28
    return 30 if m in (4, 6, 9, 11) else 31


class Closer:
    def __init__(self, client, code, scale):
        self.client, self.code, self.scale = client, code, scale
        self.kinds, self.currency = {}, {}

    def counts(self, account):
        """Whether the account's lines go into the closing entry."""
        c = self.client
        if account not in self.kinds:
            self.kinds[account] = c.@@lg_account_type(«account»)
        if self.kinds[account] not in ("income", "expense"):
            return False
        if account not in self.currency:
            self.currency[account] = c.@@lg_account_currency(«account»)
        return self.currency[account] == self.code

    def sums(self, period):
        c = self.client
        net, after = {}, 0
        while True:
            page = c.@@lg_entries_dated(«period * 100 + 1, period * 100 + 31, after, 100»)
            for seq in page:
                for account, v in c.@@lg_entry_lines(«seq»):
                    if self.counts(account):
                        net[account] = net.get(account, 0) + v
            if len(page) < 100:
                return {a: v for a, v in net.items() if v}
            after = page[-1]

    def close(self, period):
        c = self.client
        if c.@@lg_period_closed(«period»):
            return "already closed"
        key = f"close:{period}"
        try:
            msg = f"entry {c.@@lg_entry_by_key(«key»)} exists"
        except ledger.NotFound:
            msg = self.post(period, key)
        c.@@lg_close_period(«period»)
        return msg

    def post(self, period, key):
        c = self.client
        net = self.sums(period)
        if not net:
            return "no entry"
        total = sum(net.values())
        draft = c.@@lg_new_draft(«"closing"»)
        try:
            for account in sorted(net):
                c.@@lg_draft_add(«draft, account, -net[account]»)
            if total:
                c.@@lg_draft_add(«draft, RETAINED, total»)
            seq = c.@@lg_post(«draft, key, period * 100 + last_day(period)»)
        except ledger.Error:
            c.@@lg_draft_discard(«draft»)
            raise
        return f"entry {seq} profit {money(-total, self.scale)} {self.code}"


def main():
    c = ledger.connect()
    out = []
    try:
        code = c.@@lg_account_currency(«RETAINED»)
        scale = c.@@lg_currency_scale(«code»)
    except ledger.Error as e:
        sys.stdout.write(f"{RETAINED}: {e.kind}\n")
        return
    closer = Closer(c, code, scale)
    for text in sys.stdin.read().split():
        try:
            out.append(f"{text}: {closer.close(int(text))}")
        except ledger.Error as e:
            out.append(f"{text}: {e.kind}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
