import sys

import gridline


def main():
    lines = sys.stdin.read().splitlines()
    _, m, layer, wall, trail = lines[0].split()
    wall = int(wall)
    client = gridline.connect()
    out = []
    try:
        if not client.@@gl_has_layer(«m, layer»):
            print("no layer")
            return
        if not client.@@gl_has_layer(«m, trail»):
            client.@@gl_add_layer(«m, trail, 0»)
            out.append("new trail")
    except gridline.NotFound:
        print("no map")
        return
    extent = None
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "trail":
                if extent is None:
                    extent = client.@@gl_extent(«m»)
                bare = client.@@gl_count(«m, trail, extent, 0»)
                out.append(f"trail {extent.w * extent.h - bare}")
                continue
            a, b = gridline.Point(n[0], n[1]), gridline.Point(n[2], n[3])
            if f[0] == "dist":
                d = [client.@@gl_distance(«a, b, k») for k in ("manhattan", "chebyshev", "euclid2")]
                out.append(f"manhattan {d[0]} chebyshev {d[1]} euclid2 {d[2]}")
            elif f[0] == "steps":
                out.append(str(client.@@gl_steps(«m, layer, a, b, wall»)))
            elif f[0] == "look":
                try:
                    p = client.@@gl_first_hit(«m, layer, a, b, wall»)
                    out.append(f"hit {p.x} {p.y}")
                except gridline.NotFound:
                    out.append("clear")
            elif f[0] == "walk":
                route = client.@@gl_route(«m, layer, a, b, wall»)
                head = f"steps {len(route) - 1} cost {client.@@gl_path_cost(«m, layer, route»)}"
                try:
                    out.append(f"{head} marked {client.@@gl_fill_line(«m, trail, route, n[4]»)}")
                except gridline.Locked:
                    out.append(f"{head} locked")
        except gridline.OutOfBounds:
            out.append("outside")
        except gridline.Unreachable:
            out.append("unreachable")
        except gridline.Invalid:
            out.append("invalid")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
