import sys

import gridline


def rect(x0, y0, x1, y1):
    return gridline.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def corners(r):
    return f"{r.x} {r.y} {r.x + r.w - 1} {r.y + r.h - 1}"


def main():
    lines = sys.stdin.read().splitlines()
    _, m, layer = lines[0].split()
    client = gridline.connect()
    out = []
    try:
        if not client.@@gl_has_layer(«m, layer»):
            print("no layer")
            return
    except gridline.NotFound:
        print("no map")
        return
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "at":
                out.append(str(client.@@gl_get(«m, layer, gridline.Point(n[0], n[1])»)))
            elif f[0] == "box":
                r = rect(*n)
                total = client.@@gl_sum(«m, layer, r»)
                lo, hi = client.@@gl_extrema(«m, layer, r»)
                out.append(f"sum {total} min {lo} max {hi}")
            elif f[0] == "where":
                try:
                    out.append(corners(client.@@gl_bounds(«m, layer, n[0]»)))
                except gridline.NotFound:
                    out.append("none")
            elif f[0] == "region":
                p = gridline.Point(n[0], n[1])
                size = client.@@gl_region_size(«m, layer, p»)
                out.append(f"{size} in {corners(client.@@gl_region_bounds(«m, layer, p»))}")
            elif f[0] == "sight":
                a, b = gridline.Point(n[0], n[1]), gridline.Point(n[2], n[3])
                try:
                    hit = client.@@gl_first_hit(«m, layer, a, b, n[4]»)
                    out.append(f"blocked at {hit.x} {hit.y}")
                except gridline.NotFound:
                    out.append("clear")
            elif f[0] == "cost":
                pts = [gridline.Point(n[i], n[i + 1]) for i in range(0, len(n), 2)]
                out.append(str(client.@@gl_path_cost(«m, layer, pts»)))
        except gridline.OutOfBounds:
            out.append("outside")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
