import sys

import gridline


def main():
    lines = sys.stdin.read().splitlines()
    _, m, layer, w, h = lines[0].split()
    client = gridline.connect()
    out = []
    try:
        has = client.@@gl_has_layer(«m, layer»)
    except gridline.NotFound:
        client.@@gl_create_map(«m, int(w), int(h)»)
        out.append("new map")
        has = False
    if not has:
        client.@@gl_add_layer(«m, layer, 0»)
        out.append("new layer")
    extent = None
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "dot":
                out.append(f"was {client.@@gl_set(«m, layer, gridline.Point(n[0], n[1]), n[2]»)}")
            elif f[0] == "rect":
                x0, y0, x1, y1, v = n
                r = gridline.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)
                out.append(f"changed {client.@@gl_fill_rect(«m, layer, r, v»)}")
            elif f[0] == "frame":
                x0, y0, x1, y1, v = n
                corners = [(x0, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0)]
                pts = [gridline.Point(x, y) for x, y in corners]
                out.append(f"changed {client.@@gl_fill_line(«m, layer, pts, v»)}")
            elif f[0] == "line":
                pts = [gridline.Point(n[i], n[i + 1]) for i in range(0, len(n) - 1, 2)]
                out.append(f"changed {client.@@gl_fill_line(«m, layer, pts, n[-1]»)}")
            elif f[0] == "flood":
                out.append(f"changed {client.@@gl_flood(«m, layer, gridline.Point(n[0], n[1]), n[2]»)}")
            elif f[0] in ("swap", "show"):
                if extent is None:
                    extent = client.@@gl_extent(«m»)
                cells = client.@@gl_read_rect(«m, layer, extent»)
                if f[0] == "show":
                    for y in range(extent.h):
                        out.append(" ".join(map(str, cells[y * extent.w:(y + 1) * extent.w])))
                else:
                    a, b = n
                    swapped = [b if v == a else a if v == b else v for v in cells]
                    out.append(f"changed {client.@@gl_write_rect(«m, layer, extent, swapped»)}")
        except gridline.OutOfBounds:
            out.append("outside")
        except gridline.Locked:
            out.append("locked")
        except gridline.Invalid:
            out.append("invalid")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
