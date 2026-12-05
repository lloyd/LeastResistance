import sys

import parcelpost

ORDER = ["created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"]


def main():
    client = parcelpost.connect()
    found, status, touched, out = {}, {}, [], []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        t = f[0]
        if t not in found:
            try:
                found[t] = client.@@pp_find_tracking(«t»)
            except parcelpost.Invalid:
                found[t] = "invalid"
            except parcelpost.NotFound:
                found[t] = "unknown"
        p = found[t]
        if p in ("invalid", "unknown"):
            out.append(f"{t} {p}")
            continue
        if p not in touched:
            touched.append(p)
        try:
            if f[1] == "scan":
                status[p] = client.@@pp_scan(«p, f[2], f[3]»)
            elif f[1] == "hold":
                client.@@pp_hold(«p, f[2]»)
                status[p] = "held"
            else:
                status[p] = client.@@pp_release(«p»)
            out.append(f"{t} {status[p]}")
        except parcelpost.Illegal:
            out.append(f"{t} rejected")
        except parcelpost.Invalid:
            out.append(f"{t} invalid")
    for p in touched:
        if p not in status:
            status[p] = client.@@pp_parcel_status(«p»)
    out.append(f"summary {len(touched)}")
    for s in ORDER:
        n = sum(1 for p in touched if status[p] == s)
        if n:
            out.append(f"  {s} {n}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
