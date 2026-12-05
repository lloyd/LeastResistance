import sys

import ledger

TYPES = ["asset", "liability", "equity", "income", "expense"]


def money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


class Chart:
    def __init__(self, client, out):
        self.client = client
        self.out = out
        self.scales = {}

    def children(self, parent):
        names, after = [], ""
        while True:
            page = self.client.@@lg_children(«parent, after, 100»)
            names += page
            if len(page) < 100:
                return names
            after = page[-1]

    def show(self, name, depth, code, as_of):
        total = self.client.@@lg_rollup(«name, as_of»)
        mark = " closed" if self.client.@@lg_account_closed(«name») else ""
        self.out.append(f"{'  ' * depth}{name} {money(total, self.scales[code])} {code}{mark}")
        for child in self.children(name):
            self.show(child, depth + 1, code, as_of)
        return total

    def tree(self, name, as_of):
        code = self.client.@@lg_account_currency(«name»)
        if code not in self.scales:
            self.scales[code] = self.client.@@lg_currency_scale(«code»)
        return code, self.show(name, 0, code, as_of)


def main():
    client = ledger.connect()
    out = []
    chart = Chart(client, out)
    last = client.@@lg_last_seq()
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "last":
            as_of = last
        elif f[0].lstrip("-").isdigit() and 0 <= int(f[0]) <= last:
            as_of = int(f[0])
        else:
            out.append(f"as of {f[0]}: invalid")
            continue
        out.append(f"as of {as_of}")
        if len(f) > 1:
            try:
                chart.tree(f[1], as_of)
            except ledger.Invalid:
                out.append(f"{f[1]}: invalid")
            except ledger.NotFound:
                out.append(f"{f[1]}: not found")
            continue
        totals = {}
        for name in chart.children(""):
            kind = client.@@lg_account_type(«name»)
            code, total = chart.tree(name, as_of)
            totals[(kind, code)] = totals.get((kind, code), 0) + total
        for kind in TYPES:
            for code in sorted(k for t, k in totals if t == kind):
                out.append(f"total {kind} {code} {money(totals[(kind, code)], chart.scales[code])}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
