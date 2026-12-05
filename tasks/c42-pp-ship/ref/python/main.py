import sys

import parcelpost

WHY = {"bad_address": "bad route", "unavailable": "carrier down", "insufficient": "insufficient funds"}


def order(client, account, keys, f):
    if f[0] not in keys or f[1] not in keys:
        return "unknown address"
    weight, length, width, height = (int(x) for x in f[2:6])
    carrier, service = f[6], f[7]
    try:
        p = client.@@pp_create_parcel(«account, weight, length, width, height»)
    except parcelpost.Invalid:
        return "invalid parcel"
    try:
        client.@@pp_set_route(«p, keys[f[0]], keys[f[1]]»)
        q = client.@@pp_get_quote(«p, carrier, service»)
        label = client.@@pp_buy_label(«q»)
    except parcelpost.Error as e:
        client.@@pp_cancel_parcel(«p»)
        return WHY.get(e.kind, "no service")
    return f"{p} {client.@@pp_label_tracking(«label»)} {client.@@pp_label_price(«label»)}"


def main():
    lines = [ln.split() for ln in sys.stdin.read().splitlines() if ln.strip()]
    account = lines[0][1]
    client = parcelpost.connect()
    out = []
    try:
        closed = client.@@pp_account_status(«account») == "closed"
    except parcelpost.NotFound:
        client.@@pp_open_account(«account»)
        out.append(f"opened {account}")
        closed = False
    if closed:
        out.append(f"{account} closed")
    else:
        keys, orders = {}, 0
        for f in lines[1:]:
            if f[0] == "deposit":
                try:
                    out.append(f"balance {client.@@pp_deposit(«account, int(f[1])»)}")
                except parcelpost.Invalid:
                    out.append("invalid amount")
            elif f[0] == "address":
                keys.pop(f[1], None)
                try:
                    keys[f[1]] = client.@@pp_add_address(«account, f[2], f[3], f[4]»)
                    out.append(f"{f[1]} {keys[f[1]]}")
                except parcelpost.BadAddress:
                    out.append(f"{f[1]} bad address")
            elif f[0] == "order":
                orders += 1
                out.append(f"order {orders}: {order(client, account, keys, f[1:])}")
        out.append(f"balance {client.@@pp_balance(«account»)}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
