import sys

import cronicle

PAGE = 20


def series(client, f):
    res, count, length, who, rule = f[1], int(f[3]), int(f[5]), f[6], " ".join(f[7:])
    try:
        first = client.@@cr_parse_date(«f[2]»)
        minute = client.@@cr_parse_time(«f[4]»)
        dates = client.@@cr_occurrences(«rule, first, count»)
    except cronicle.Invalid:
        return ["invalid"]
    out, booked = [], 0
    for d in dates:
        try:
            s = client.@@cr_stamp(«d, minute»)
            bid = client.@@cr_book(«res, s, s + length, who»)
            out.append(f"{client.@@cr_format_date(«d»)} #{bid}")
            booked += 1
        except cronicle.Blocked:
            out.append(f"{client.@@cr_format_date(«d»)} closed")
        except cronicle.Conflict:
            out.append(f"{client.@@cr_format_date(«d»)} taken")
        except cronicle.Invalid:
            return ["invalid"]
        except cronicle.NotFound:
            return ["missing"]
    return out + [f"booked {booked} of {len(dates)}"]


def clear(client, res, who, a, b):
    try:
        since = client.@@cr_stamp(«client.@@cr_parse_date(«a»), 0»)
        till = client.@@cr_stamp(«client.@@cr_parse_date(«b»), 999») + 1
        n, at = 0, since
        while True:
            page = client.@@cr_bookings(«res, at, till, PAGE»)
            for bk in page:
                if bk.who == who:
                    client.@@cr_cancel(«bk.id»)
                    n += 1
            if len(page) < PAGE:
                break
            at = page[-1].start + 1
    except cronicle.Invalid:
        return ["invalid"]
    except cronicle.NotFound:
        return ["missing"]
    return [f"cleared {n}"]


def main():
    client = cronicle.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if len(f) >= 8 and f[0] == "series":
            out += series(client, f)
        elif len(f) == 5 and f[0] == "clear":
            out += clear(client, *f[1:])
    sys.stdout.write("".join(x + "\n" for x in out))


main()
