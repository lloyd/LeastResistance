import sys

import parcelpost


def main():
    client = parcelpost.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        t = line.strip()
        if not t:
            continue
        try:
            p = client.@@pp_find_tracking(«t»)
        except parcelpost.Invalid:
            out.append(f"{t} invalid")
            continue
        except parcelpost.NotFound:
            out.append(f"{t} unknown")
            continue
        status = client.@@pp_parcel_status(«p»)
        head = f"{t} {p} {status}"
        if status == "held":
            head += " " + client.@@pp_hold_reason(«p»)
        out.append(head)
        events = []
        while True:
            page = client.@@pp_history(«p, len(events), 20»)
            events += page
            if len(page) < 20:
                break
        out.extend(f"  {i} {code} {place}" for i, (code, place) in enumerate(events, 1))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
