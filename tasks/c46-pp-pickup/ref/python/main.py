import sys

import parcelpost


def retry(fn, arg):
    """Calls fn(arg), repeating it after up to two retryable failures; the third is raised."""
    for attempt in range(3):
        try:
            return fn(arg)
        except parcelpost.Retryable:
            if attempt == 2:
                raise
    return None


def buy(client, p, carrier, service):
    q = client.@@pp_get_quote(«p, carrier, service»)
    failures = 0
    while True:
        try:
            return client.@@pp_buy_label(«q»)
        except parcelpost.Retryable:
            failures += 1
            if failures == 3:
                raise
        except parcelpost.Expired:
            q = client.@@pp_get_quote(«p, carrier, service»)


def shipment(client, n, account, origin, day, items):
    parcels, labels = [], []
    for k, (to, weight, length, width, height, carrier, service) in enumerate(items, 1):
        try:
            p = client.@@pp_create_parcel(«account, int(weight), int(length), int(width), int(height)»)
            parcels.append(p)
            client.@@pp_set_route(«p, origin, to»)
            labels.append(buy(client, p, carrier, service))
        except parcelpost.Error as e:
            out = [f"shipment {n} failed at parcel {k}: {e.kind}"]
            stuck = set()
            for p, label in zip(parcels, labels, strict=False):
                try:
                    retry(lambda x: client.@@pp_void_label(«x»), label)
                except parcelpost.Retryable:
                    out.append(f"  stuck {label}")
                    stuck.add(p)
            for p in parcels:
                if p not in stuck:
                    client.@@pp_cancel_parcel(«p»)
            return out
    try:
        pickup = client.@@pp_create_pickup(«account, origin, int(day)»)
    except parcelpost.Error as e:
        head = f"shipment {n} not picked up: {e.kind}"
    else:
        for p in parcels:
            client.@@pp_pickup_add(«pickup, p»)
        try:
            accepted = retry(lambda x: client.@@pp_complete_pickup(«x»), pickup)
            head = f"shipment {n} picked up {pickup} {accepted}"
        except parcelpost.Retryable:
            client.@@pp_cancel_pickup(«pickup»)
            head = f"shipment {n} not picked up: retryable"
    out = [head]
    for p, label in zip(parcels, labels, strict=False):
        out.append(f"  {p} {client.@@pp_label_tracking(«label»)} {client.@@pp_label_price(«label»)}")
    return out


def main():
    lines = [ln.split() for ln in sys.stdin.read().splitlines() if ln.strip()]
    client = parcelpost.connect()
    out, i, n = [], 0, 0
    while i < len(lines):
        head, items = lines[i], []
        i += 1
        while lines[i][0] != "end":
            items.append(lines[i])
            i += 1
        i += 1
        n += 1
        out += shipment(client, n, head[1], head[2], head[3], items)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
