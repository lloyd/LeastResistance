import sys

import gridline

FAILURES = [
    (gridline.NotFound, "missing"),
    (gridline.Conflict, "exists"),
    (gridline.Full, "full"),
    (gridline.OutOfBounds, "outside"),
    (gridline.Locked, "locked"),
    (gridline.Invalid, "invalid"),
]


def rect(x0, y0, x1, y1):
    return gridline.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def flatten(client, m, extent, target, sources):
    client.@@gl_clone_layer(«m, sources[0], target»)
    total = 0
    try:
        for src in sources[1:]:
            total += client.@@gl_stamp(«m, src, extent, target, gridline.Point(0, 0), 0»)
    except gridline.Error:
        client.@@gl_drop_layer(«m, target»)
        raise
    return total


def main():
    lines = sys.stdin.read().splitlines()
    m = lines[0].split()[1]
    client = gridline.connect()
    out = []
    try:
        extent = client.@@gl_extent(«m»)
    except gridline.NotFound:
        print("no map")
        return
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        try:
            if f[0] == "new":
                client.@@gl_add_layer(«m, f[1], int(f[2])»)
                out.append("ok")
            elif f[0] == "dup":
                client.@@gl_clone_layer(«m, f[1], f[2]»)
                out.append("ok")
            elif f[0] == "rename":
                client.@@gl_rename_layer(«m, f[1], f[2]»)
                out.append("ok")
            elif f[0] == "drop":
                client.@@gl_drop_layer(«m, f[1]»)
                out.append("ok")
            elif f[0] == "layers":
                out.append(" ".join(["layers", *client.@@gl_layers(«m»)]))
            elif f[0] in ("stamp", "copy"):
                r = rect(*map(int, f[2:6]))
                at = gridline.Point(int(f[7]), int(f[8]))
                if f[0] == "stamp":
                    n = client.@@gl_stamp(«m, f[1], r, f[6], at, 0»)
                else:
                    n = client.@@gl_copy_rect(«m, f[1], r, f[6], at»)
                out.append(f"changed {n}")
            elif f[0] == "lock":
                out.append(f"lock {client.@@gl_lock(«m, rect(*map(int, f[1:5]))»)}")
            elif f[0] == "unlock":
                client.@@gl_unlock(«m, int(f[1])»)
                out.append("ok")
            elif f[0] == "locks":
                held = client.@@gl_locks(«m»)
                for i, r in held:
                    out.append(f"{i} {r.x} {r.y} {r.x + r.w - 1} {r.y + r.h - 1}")
                out.append(f"locks {len(held)}")
            elif f[0] == "flatten":
                out.append(f"changed {flatten(client, m, extent, f[1], f[2:])}")
        except gridline.Error as e:
            out.append(next(word for kind, word in FAILURES if isinstance(e, kind)))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
