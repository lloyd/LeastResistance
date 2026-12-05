import sys

import cronicle

REASONS = {"invalid": "invalid", "not_found": "missing", "blocked": "blocked", "conflict": "taken"}


def start_of(client, date, time):
    return client.@@cr_stamp(«client.@@cr_parse_date(«date»), client.@@cr_parse_time(«time»)»)


def request(client, f):
    op = f[0]
    if op in ("book", "bump"):
        res, length, who = f[1], int(f[4]), f[5]
        s = start_of(client, f[2], f[3])
        try:
            return f"#{client.@@cr_book(«res, s, s + length, who»)}"
        except cronicle.Conflict:
            if op == "book":
                raise
        try:
            found = client.@@cr_first_fit(«res, s, length»)
        except cronicle.NotFound:
            return "taken"
        if found // 1000 != s // 1000:
            return "taken"
        bid = client.@@cr_book(«res, found, found + length, who»)
        return f"#{bid} at {client.@@cr_format_time(«found % 1000»)}"
    if op == "cancel":
        client.@@cr_cancel(«int(f[1])»)
        return f"cancelled #{f[1]}"
    if op == "move":
        client.@@cr_move(«int(f[1]), start_of(client, f[2], f[3])»)
        return f"moved #{f[1]}"
    if op == "shift":
        bk = client.@@cr_booking(«int(f[1])»)
        day = client.@@cr_add_days(«client.@@cr_stamp_date(«bk.start»), int(f[2])»)
        client.@@cr_move(«bk.id, client.@@cr_stamp(«day, bk.start % 1000»)»)
        return f"moved #{bk.id} to {client.@@cr_format_date(«day»)}"
    if op == "show":
        bk = client.@@cr_booking(«int(f[1])»)
        base = bk.start - bk.start % 1000
        date = client.@@cr_format_date(«client.@@cr_stamp_date(«bk.start»)»)
        span = f"{client.@@cr_format_time(«bk.start - base»)}-{client.@@cr_format_time(«bk.stop - base»)}"
        return f"#{bk.id} {bk.resource} {date} {span} {bk.who}"
    return None


def main():
    client = cronicle.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        try:
            r = request(client, f)
        except cronicle.Error as e:
            r = REASONS[e.kind]
        if r is not None:
            out.append(r)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
