import sys

import parcelpost


def buy(client, p, service, carriers):
    for carrier in carriers:
        try:
            q = client.@@pp_get_quote(«p, carrier, service»)
        except (parcelpost.Unavailable, parcelpost.NotFound, parcelpost.Invalid):
            continue
        except parcelpost.Conflict:
            return "not ready"
        failures = 0
        while failures < 3:
            try:
                label = client.@@pp_buy_label(«q»)
            except parcelpost.Retryable:
                failures += 1
                continue
            except parcelpost.Expired:
                q = client.@@pp_get_quote(«p, carrier, service»)
                continue
            except parcelpost.Insufficient:
                return "insufficient funds"
            return f"{client.@@pp_label_tracking(«label»)} {client.@@pp_label_price(«label»)}"
    return "failed"


def main():
    client = parcelpost.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if f:
            out.append(f"{f[0]} {buy(client, f[0], f[1], f[2:])}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
