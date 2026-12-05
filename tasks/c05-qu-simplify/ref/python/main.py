import sys
from functools import cmp_to_key

import quant


def main():
    client = quant.connect()
    dim_of, factor, ranked = {}, {}, {}

    def bigger_first(a, b):
        x, y = factor[a][0] * factor[b][1], factor[b][0] * factor[a][1]
        return (x < y) - (x > y)

    out = []
    for line in sys.stdin.read().split("\n")[:-1]:
        try:
            q = client.@@qu_parse(«line»)
        except quant.Invalid:
            out.append("invalid")
            continue
        except quant.NotFound:
            out.append("unknown")
            continue
        if q.unit not in dim_of:
            dim_of[q.unit] = client.@@qu_dimension_of(«q.unit»)
        d = dim_of[q.unit]
        if d not in ranked:
            names = client.@@qu_units(«d»)
            for n in names:
                if n not in factor:
                    factor[n] = client.@@qu_factor(«n»)
            ranked[d] = sorted(sorted(names), key=cmp_to_key(bigger_first))
        for cand in ranked[d]:
            try:
                r = client.@@qu_convert(«q, cand, "exact"»)
            except quant.Inexact:
                continue
            out.append(f"{r.amount} {r.unit}")
            break
    sys.stdout.write("".join(x + "\n" for x in out))


main()
