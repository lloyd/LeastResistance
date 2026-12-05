import sys

import cronicle

PAGE = 20


def agenda(client, res, a, b):
    try:
        first = client.@@cr_parse_date(«a»)
        last = client.@@cr_parse_date(«b»)
    except cronicle.Invalid:
        return ["bad date"]
    since = client.@@cr_stamp(«first, 0»)
    till = client.@@cr_stamp(«last, 999») + 1
    if till < since:
        return ["bad range"]
    rows, at = [], since
    try:
        while True:
            page = client.@@cr_bookings(«res, at, till, PAGE»)
            rows += page
            if len(page) < PAGE:
                break
            at = page[-1].start + 1
    except (cronicle.NotFound, cronicle.Invalid):
        return ["no such resource"]
    out = []
    for bk in rows:
        day = client.@@cr_stamp_date(«bk.start»)
        base = bk.start - bk.start % 1000
        try:
            weekday = f"w{client.@@cr_weekday(«day»)}"
        except cronicle.Outside:
            weekday = "fold"
        start = client.@@cr_format_time(«bk.start - base»)
        stop = client.@@cr_format_time(«bk.stop - base»)
        out.append(f"{client.@@cr_format_date(«day»)} {weekday} {start}-{stop} {bk.who} #{bk.id}")
    out.append(f"total {len(rows)}")
    return out


def main():
    client = cronicle.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if len(f) == 3:
            out += agenda(client, *f)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
