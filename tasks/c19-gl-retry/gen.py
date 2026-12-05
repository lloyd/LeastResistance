from lr.libs import oracle

FIXTURE = """map shop 8 5
lock 1 6 3 2 2
layer floor
row 1 1 1 1 1 1 1 1
row 1 2 2 1 1 3 3 1
row 1 2 2 1 1 3 3 1
row 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1
layer tiles
row 0 0 0 0 0 0 0 0
row 0 5 5 5 0 0 0 0
row 0 5 6 5 0 0 0 0
row 0 5 5 5 0 0 0 0
row 0 0 0 0 0 0 0 0
busy shop floor 2
busy shop floor 4
busy shop floor 5
busy shop floor 6
busy shop tiles 1
busy shop tiles 3
"""

TRIES = 3


def _rect(lib, x0, y0, x1, y1):
    return lib.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def solve(case):
    lib = oracle("gridline", case["fixtures"]["gridline"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    m = lines[0].split()[1]
    out = []
    tally = {"attempts": 0, "busy": 0}

    def write(fn, *args):
        for n in range(TRIES):
            tally["attempts"] += 1
            try:
                return fn(m, *args)
            except lib.Busy:
                tally["busy"] += 1
                if n == TRIES - 1:
                    raise
        raise AssertionError

    for line in lines[1:]:
        f = line.split()
        layer = f[1]
        n = [int(v) for v in f[2:] if v.lstrip("-").isdigit()]
        try:
            if f[0] == "set":
                out.append(f"was {write(c.gl_set, layer, lib.Point(n[0], n[1]), n[2])}")
            elif f[0] == "fill":
                out.append(f"changed {write(c.gl_fill_rect, layer, _rect(lib, *n[:4]), n[4])}")
            elif f[0] == "flood":
                out.append(f"changed {write(c.gl_flood, layer, lib.Point(n[0], n[1]), n[2])}")
            elif f[0] == "recolor":
                out.append(f"changed {write(c.gl_replace, layer, _rect(lib, *n[:4]), n[4], n[5])}")
            elif f[0] == "bump":
                out.append(f"changed {write(c.gl_shift, layer, _rect(lib, *n[:4]), n[4])}")
            elif f[0] == "copy":
                x0, y0, x1, y1 = (int(v) for v in f[2:6])
                at = lib.Point(int(f[7]), int(f[8]))
                out.append(f"changed {write(c.gl_copy_rect, layer, _rect(lib, x0, y0, x1, y1), f[6], at)}")
            elif f[0] == "move":
                src = _rect(lib, *n[:4])
                at = lib.Point(n[4], n[5])
                vals = c.gl_read_rect(m, layer, src)
                moved = write(c.gl_copy_rect, layer, src, layer, at)
                left = []
                for y in range(src.y, src.y + src.h):
                    for x in range(src.x, src.x + src.w):
                        if at.x <= x < at.x + src.w and at.y <= y < at.y + src.h:
                            left.append(vals[(y - at.y) * src.w + (x - at.x)])
                        else:
                            left.append(0)
                try:
                    out.append(f"moved {moved} cleared {write(c.gl_write_rect, layer, src, left)}")
                except lib.Error as e:
                    out.append(f"moved {moved} then {e.kind}")
        except lib.Error as e:
            out.append({"not_found": "missing", "out_of_bounds": "outside"}.get(e.kind, e.kind))
    out.append(f"attempts {tally['attempts']} busy {tally['busy']}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"gridline": c._dump()}, "calls": {"gridline": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"gridline": fixture}}


def public():
    return [
        _case("map shop\nset floor 0 0 7\nfill floor 1 1 2 2 4\nflood floor 7 0 9\nrecolor tiles 0 0 7 4 5 8\n"),
        _case("map shop\nmove tiles 1 1 3 3 2 1\nbump floor 0 4 7 4 -1\nset floor 9 0 1\nset floor 0 0 1\ncopy floor 0 0 1 1 tiles 0 3\n"),
        _case("map shop\nfill tiles 0 0 1 1 2\nset rugs 0 0 1\nmove floor 5 1 6 2 6 0\nfill floor 7 4 7 4 3\nbump floor 0 0 0 0 999999999\nset tiles 0 4 3\n"),
        _case("map shop\n" + "".join(f"set floor {i % 8} {i // 8} {i}\n" for i in range(12))),
        _case("map attic\nset floor 0 0 1\n"),
    ]


def _cells(rng, w, h, palette, shapes):
    cells = [rng.choice(palette)] * (w * h)
    for _ in range(shapes):
        v = rng.choice(palette)
        x, y = rng.randrange(w), rng.randrange(h)
        if rng.random() < 0.75:
            rw, rh = rng.randint(1, max(1, w // 3)), rng.randint(1, max(1, h // 3))
        else:
            rw, rh = 1, 1
        for yy in range(y, min(h, y + rh)):
            for xx in range(x, min(w, x + rw)):
                cells[yy * w + xx] = v
    return cells


def _fixture(maps, busy=()):
    """maps: name -> (w, h, locks, layers) with locks [(id, x, y, w, h)] and
    layers {name: cells}; busy: [(map, layer, attempt)]."""
    out = []
    for name, (w, h, locks, layers) in sorted(maps.items()):
        out.append(f"map {name} {w} {h}")
        out.extend("lock " + " ".join(map(str, lk)) for lk in locks)
        for lname, cells in sorted(layers.items()):
            out.append(f"layer {lname}")
            out.extend("row " + " ".join(map(str, cells[y * w:(y + 1) * w])) for y in range(h))
    out.extend(f"busy {m} {l} {k}" for m, l, k in busy)
    return "".join(x + "\n" for x in out)

_LAYERS = ["floor", "tiles", "rugs", "paint"]


def _busy(rng, name, layers):
    out = []
    for layer in layers:
        density = rng.choice([0.0, 0.1, 0.25, 0.5])
        k = 1
        while k <= 200:
            if rng.random() < density:
                run = rng.choice([1, 1, 2, 3, 4])
                out.extend((name, layer, k + j) for j in range(run))
                k += run
            k += 1
    rng.shuffle(out)
    return out


def hidden(rng):
    cases = []
    for k in range(40):
        w, h = rng.randint(1, 64 if k >= 30 else 16), rng.randint(1, 64 if k >= 30 else 12)
        names = rng.sample(_LAYERS, rng.randint(1, 3))
        layers = {ln: _cells(rng, w, h, [0, 1, 2, 3], rng.randint(0, 8)) for ln in names}
        locks = []
        for i in range(rng.choice([0, 1, 1, 2])):
            x, y = rng.randrange(w), rng.randrange(h)
            locks.append((i + 1, x, y, rng.randint(1, max(1, (w - x) // 2)), rng.randint(1, max(1, (h - y) // 2))))
        maps = {"shop": (w, h, locks, layers)}
        busy = _busy(rng, "shop", names)
        name = "shop" if rng.random() < 0.95 else "attic"

        def lay():
            return rng.choice(names) if rng.random() < 0.9 else rng.choice(_LAYERS)

        def xy(n):
            return rng.randrange(n) if rng.random() < 0.94 else rng.choice([-1, n])

        def box():
            x0, y0 = xy(w), xy(h)
            return f"{x0} {y0} {min(w - 1, x0 + rng.randint(-2, 5))} {min(h - 1, y0 + rng.randint(-2, 4))}"

        lines = [f"map {name}"]
        for _ in range(rng.randint(4, 30 if k < 30 else 120)):
            op = rng.choices(["set", "fill", "flood", "recolor", "bump", "copy", "move"], [5, 4, 3, 2, 2, 2, 3])[0]
            v = rng.choice([0, 1, 2, 3, 4])
            if op in ("set", "flood"):
                lines.append(f"{op} {lay()} {xy(w)} {xy(h)} {v}")
            elif op == "fill":
                lines.append(f"fill {lay()} {box()} {v}")
            elif op == "recolor":
                lines.append(f"recolor {lay()} {box()} {rng.randint(0, 3)} {v}")
            elif op == "bump":
                d = rng.choice([1, -1, 2, 999999999]) if rng.random() < 0.95 else 1000000000
                lines.append(f"bump {lay()} {box()} {d}")
            elif op == "copy":
                lines.append(f"copy {lay()} {box()} {lay()} {xy(w)} {xy(h)}")
            else:
                lines.append(f"move {lay()} {box()} {xy(w)} {xy(h)}")
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps, busy)))
    return cases
