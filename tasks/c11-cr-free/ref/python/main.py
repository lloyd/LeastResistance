import sys

import cronicle


def answer(client, res, text, length):
    try:
        date = client.@@cr_parse_date(«text»)
    except cronicle.Invalid:
        return "bad date"
    try:
        windows = client.@@cr_free_windows(«res, date»)
    except (cronicle.NotFound, cronicle.Invalid):
        return "no such resource"
    except cronicle.Blocked:
        try:
            return f"closed: {client.@@cr_holiday(«date»)}"
        except cronicle.NotFound:
            return "closed: rest"
    fit = [(a, b) for a, b in windows if b - a >= length]
    if fit:
        base = fit[0][0] - fit[0][0] % 1000
        spans = [f"{client.@@cr_format_time(«a - base»)}-{client.@@cr_format_time(«b - base»)}" for a, b in fit]
        return "free: " + " ".join(spans)
    start = client.@@cr_stamp(«client.@@cr_add_days(«date, 1»), 0»)
    try:
        found = client.@@cr_first_fit(«res, start, length»)
    except cronicle.NotFound:
        return "full; next: none"
    return f"full; next: {client.@@cr_format_stamp(«found»)}"


def main():
    client = cronicle.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if len(f) == 3:
            out.append(answer(client, f[0], f[1], int(f[2])))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
