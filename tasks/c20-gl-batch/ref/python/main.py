import sys

import gridline

TRIES = 3


def rect(x0, y0, x1, y1):
    return gridline.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def apply(client, m, layer, f):
    """One batch command as one write call; how many cells it changed."""
    n = [int(v) for v in f[1:]]
    if f[0] == "set":
        return int(client.@@gl_set(«m, layer, gridline.Point(n[0], n[1]), n[2]») != n[2])
    if f[0] == "fill":
        return client.@@gl_fill_rect(«m, layer, rect(*n[:4]), n[4]»)
    if f[0] == "flood":
        return client.@@gl_flood(«m, layer, gridline.Point(n[0], n[1]), n[2]»)
    if f[0] == "recolor":
        return client.@@gl_replace(«m, layer, rect(*n[:4]), n[4], n[5]»)
    if f[0] == "bump":
        return client.@@gl_shift(«m, layer, rect(*n[:4]), n[4]»)
    if f[0] == "paste":
        return client.@@gl_copy_rect(«m, layer, rect(*n[:4]), layer, gridline.Point(n[4], n[5])»)
    pts = [gridline.Point(n[i], n[i + 1]) for i in range(0, len(n) - 1, 2)]
    return client.@@gl_fill_line(«m, layer, pts, n[-1]»)


def run_batch(client, m, layer, body):
    """Applies every command or none; the line to print."""
    scratch = layer + "_undo"
    try:
        client.@@gl_clone_layer(«m, layer, scratch»)
    except gridline.NotFound:
        return "no layer"
    total = 0
    for k, f in enumerate(body, 1):
        for t in range(TRIES):
            try:
                total += apply(client, m, layer, f)
                break
            except gridline.Busy:
                if t < TRIES - 1:
                    continue
                kind = "busy"
            except gridline.Error as e:
                kind = "outside" if e.kind == "out_of_bounds" else e.kind
            client.@@gl_drop_layer(«m, layer»)
            client.@@gl_rename_layer(«m, scratch, layer»)
            return f"undone at {k} {kind}"
    client.@@gl_drop_layer(«m, scratch»)
    return f"done {total}"


def main():
    lines = [ln.split() for ln in sys.stdin.read().splitlines() if ln.strip()]
    m = lines[0][1]
    client = gridline.connect()
    try:
        extent = client.@@gl_extent(«m»)
    except gridline.NotFound:
        print("no map")
        return
    out = []
    i = 1
    while i < len(lines):
        j = i + 1
        while lines[j][0] != "end":
            j += 1
        out.append(run_batch(client, m, lines[i][1], lines[i + 1:j]))
        i = j + 1
    for layer in client.@@gl_layers(«m»):
        out.append(f"{layer} {client.@@gl_sum(«m, layer, extent»)}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
