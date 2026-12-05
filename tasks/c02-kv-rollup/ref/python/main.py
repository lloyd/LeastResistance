import sys

import kvtape


def main():
    lines = sys.stdin.read().splitlines()
    client = kvtape.connect()
    out, tapes = [], []
    for name in lines[0].split()[1:]:
        try:
            client.@@open(«name»)
            tapes.append(name)
        except kvtape.NotFound:
            out.append(f"{name} missing")
        except kvtape.Invalid:
            out.append(f"{name} invalid")
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        prefix = f[1] if len(f) > 1 else ""
        totals = {}
        for tape in tapes:
            after = ""
            while True:
                page = client.@@scan(«tape, prefix, after, 100»)
                for k, v in page:
                    s, n = totals.get(k, (0, 0))
                    totals[k] = (s + v, n + 1)
                if len(page) < 100:
                    break
                after = page[-1][0]
        grand = 0
        for k in sorted(totals):
            s, n = totals[k]
            out.append(f"{k} {s} {n}")
            grand += s
        out.append(f"matched {len(totals)} total {grand}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
