import sys

import parcelpost


def main():
    client = parcelpost.connect()
    offers = []
    for carrier in client.@@pp_list_carriers():
        if client.@@pp_carrier_up(«carrier»):
            offers += [(carrier, s) for s in client.@@pp_list_services(«carrier»)]
    out = []
    for line in sys.stdin.read().splitlines():
        p = line.strip()
        if not p:
            continue
        try:
            status = client.@@pp_parcel_status(«p»)
        except parcelpost.Invalid:
            out.append(f"{p} invalid")
            continue
        except parcelpost.NotFound:
            out.append(f"{p} unknown")
            continue
        if status != "created":
            out.append(f"{p} {status}")
            continue
        quotes = []
        try:
            for carrier, service in offers:
                try:
                    q = client.@@pp_get_quote(«p, carrier, service»)
                except parcelpost.NotFound:
                    continue
                quotes.append((client.@@pp_quote_price(«q»), carrier, service))
        except parcelpost.Conflict:
            out.append(f"{p} no route")
            continue
        quotes.sort()
        out.append(f"{p} {len(quotes)} quotes")
        out.extend(f"  {carrier} {service} {price}" for price, carrier, service in quotes)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
