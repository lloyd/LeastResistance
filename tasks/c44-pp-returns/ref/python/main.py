import sys

import parcelpost

WHY = {"unavailable": "carrier down", "not_found": "no service", "insufficient": "insufficient funds"}


def refund(client, p):
    try:
        return str(client.@@pp_void_label(«client.@@pp_parcel_label(«p»)»))
    except parcelpost.Conflict:
        return "in use"


def ship_return(client, p):
    try:
        r = client.@@pp_create_return(«p»)
    except parcelpost.Conflict:
        return "not returnable"
    carrier, service = client.@@pp_label_carrier(«client.@@pp_parcel_label(«p»)»)
    try:
        label = client.@@pp_buy_label(«client.@@pp_get_quote(«r, carrier, service»)»)
    except (parcelpost.Unavailable, parcelpost.NotFound, parcelpost.Insufficient) as e:
        client.@@pp_cancel_parcel(«r»)
        return f"failed {WHY[e.kind]}"
    return f"{r} {client.@@pp_label_tracking(«label»)} {client.@@pp_label_price(«label»)}"


def statement(client, account):
    head = f"statement {account}"
    try:
        n = client.@@pp_ledger_size(«account»)
    except parcelpost.Invalid:
        return [f"{head} invalid"]
    except parcelpost.NotFound:
        return [f"{head} unknown"]
    entries = client.@@pp_ledger(«account, max(0, n - 5), 5») if n else []
    return [f"{head} {client.@@pp_balance(«account»)}"] + [f"  {a} {m}" for a, m in entries]


def main():
    client = parcelpost.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "statement":
            out += statement(client, f[1])
            continue
        head = f"{f[0]} {f[1]}"
        try:
            p = client.@@pp_find_tracking(«f[1]»)
        except parcelpost.Invalid:
            out.append(f"{head} invalid")
            continue
        except parcelpost.NotFound:
            out.append(f"{head} unknown")
            continue
        out.append(f"{head} {refund(client, p) if f[0] == 'refund' else ship_return(client, p)}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
