import sys

import quant


def report(client, name, unit, mode):
    readings = []
    while True:
        page = client.@@qu_readings(«name, len(readings), 100»)
        readings += page
        if len(page) < 100:
            break
    if not readings:
        return f"{name}: n=0"
    total = lo = hi = None
    for r in readings:
        v = client.@@qu_convert(«r, unit, mode»)
        if total is None:
            total, lo, hi = v, r, r
            continue
        total = client.@@qu_add(«total, v»)
        if client.@@qu_compare(«r, lo») < 0:
            lo = r
        elif client.@@qu_compare(«r, hi») > 0:
            hi = r
    return (f"{name}: n={len(readings)} sum={total.amount} {total.unit} "
            f"min={lo.amount} {lo.unit} max={hi.amount} {hi.unit}")


def main():
    client = quant.connect()
    out = []
    for line in sys.stdin.read().splitlines():
        name, unit, mode = line.split(" ")
        try:
            out.append(report(client, name, unit, mode))
        except quant.Error as e:
            out.append(f"{name}: {e.kind}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
