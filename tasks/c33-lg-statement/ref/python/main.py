import sys

import ledger


def money(v, scale):
    if scale == 0:
        return str(v)
    sign = "-" if v < 0 else ""
    v = abs(v)
    return f"{sign}{v // 10**scale}.{v % 10**scale:0{scale}d}"


def main():
    client = ledger.connect()
    scales, dates, out = {}, {}, []
    for name in sys.stdin.read().split():
        try:
            code = client.@@lg_account_currency(«name»)
        except ledger.Invalid:
            out.append(f"{name}: invalid")
            continue
        except ledger.NotFound:
            out.append(f"{name}: not found")
            continue
        if code not in scales:
            scales[code] = client.@@lg_currency_scale(«code»)
        scale = scales[code]
        out.append(f"{name} {code}")
        after, total, n = 0, 0, 0
        while True:
            page = client.@@lg_register(«name, after, 100»)
            for seq, amount in page:
                if seq not in dates:
                    d = client.@@lg_entry_date(«seq»)
                    dates[seq] = f"{d // 10000:04d}-{d // 100 % 100:02d}-{d % 100:02d}"
                total += amount
                n += 1
                out.append(f"{seq} {dates[seq]} {money(amount, scale)} {money(total, scale)}")
            if len(page) < 100:
                break
            after = page[-1][0]
        out.append(f"lines {n} balance {money(total, scale)}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
