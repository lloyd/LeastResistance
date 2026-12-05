import sys

import quant

ATTEMPTS = 3


def archive(client, series, unit, reg):
    q = client.@@qu_load(«reg»)
    v = client.@@qu_convert(«q, unit, "nearest"»)
    index = client.@@qu_record(«series, v»)
    for attempt in range(1, ATTEMPTS + 1):
        try:
            client.@@qu_clear(«reg»)
            return f"{reg}: archived as {series}[{index}] = {v.amount} {v.unit}"
        except quant.Busy:
            if attempt < ATTEMPTS:
                continue
            client.@@qu_truncate(«series, index»)
            raise
        except quant.Error:
            client.@@qu_truncate(«series, index»)
            raise
    raise AssertionError("unreachable")


def matching(client, prefix):
    names, after = [], ""
    while True:
        page = client.@@qu_registers(«prefix, after, 100»)
        names += page
        if len(page) < 100:
            return names
        after = page[-1]


def main():
    lines = sys.stdin.read().splitlines()
    _, series, unit = lines[0].split(" ")
    client = quant.connect()
    try:
        client.@@qu_dimension_of(«unit»)
    except quant.Error as e:
        print(f"{unit}: {e.kind}")
        return
    out = []
    for line in lines[1:]:
        names = [line]
        if line.endswith("*"):
            names = matching(client, line[:-1])
            if not names:
                out.append(f"{line}: none")
        for reg in names:
            try:
                out.append(archive(client, series, unit, reg))
            except quant.Error as e:
                out.append(f"{reg}: {e.kind}")
    try:
        n = client.@@qu_series_length(«series»)
    except quant.NotFound:
        n = 0
    out.append(f"{series}: {n} readings")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
