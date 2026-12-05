import sys

import gridline

TRIES = 3
WORDS = {"not_found": "missing", "out_of_bounds": "outside"}


def rect(x0, y0, x1, y1):
    return gridline.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


class Writer:
    """Calls a write, trying again at once while it is busy, and counts the calls."""

    def __init__(self):
        self.calls = 0
        self.busy = 0

    def __call__(self, fn):
        for n in range(TRIES):
            self.calls += 1
            try:
                return fn()
            except gridline.Busy:
                self.busy += 1
                if n == TRIES - 1:
                    raise
        raise AssertionError("unreachable")


def command(client, write, m, f):
    """Runs one command; the line to print."""
    layer = f[1]
    nums = [int(v) for v in f[2:] if v.lstrip("-").isdigit()]
    if f[0] == "set":
        p = gridline.Point(nums[0], nums[1])
        return f"was {write(lambda: client.@@gl_set(«m, layer, p, nums[2]»))}"
    if f[0] == "move":
        return move(client, write, m, layer, rect(*nums[:4]), gridline.Point(nums[4], nums[5]))
    if f[0] in ("flood", "copy"):
        p = gridline.Point(nums[0], nums[1]) if f[0] == "flood" else gridline.Point(nums[4], nums[5])
    r = rect(*nums[:4]) if f[0] != "flood" else None
    if f[0] == "fill":
        n = write(lambda: client.@@gl_fill_rect(«m, layer, r, nums[4]»))
    elif f[0] == "flood":
        n = write(lambda: client.@@gl_flood(«m, layer, p, nums[2]»))
    elif f[0] == "recolor":
        n = write(lambda: client.@@gl_replace(«m, layer, r, nums[4], nums[5]»))
    elif f[0] == "bump":
        n = write(lambda: client.@@gl_shift(«m, layer, r, nums[4]»))
    else:
        n = write(lambda: client.@@gl_copy_rect(«m, layer, r, f[6], p»))
    return f"changed {n}"


def main():
    lines = sys.stdin.read().splitlines()
    m = lines[0].split()[1]
    client = gridline.connect()
    write = Writer()
    out = []
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        try:
            out.append(command(client, write, m, f))
        except gridline.Error as e:
            out.append(WORDS.get(e.kind, e.kind))
    out.append(f"attempts {write.calls} busy {write.busy}")
    sys.stdout.write("".join(x + "\n" for x in out))


def move(client, write, m, layer, src, at):
    vals = client.@@gl_read_rect(«m, layer, src»)
    moved = write(lambda: client.@@gl_copy_rect(«m, layer, src, layer, at»))
    left = []
    for y in range(src.y, src.y + src.h):
        for x in range(src.x, src.x + src.w):
            inside = at.x <= x < at.x + src.w and at.y <= y < at.y + src.h
            left.append(vals[(y - at.y) * src.w + x - at.x] if inside else 0)
    try:
        return f"moved {moved} cleared {write(lambda: client.@@gl_write_rect(«m, layer, src, left»))}"
    except gridline.Error as e:
        return f"moved {moved} then {WORDS.get(e.kind, e.kind)}"


main()
