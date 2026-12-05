from lr.libs import oracle

FIXTURE = """map wall 10 6
lock 1 7 0 3 2
layer paint
row 0 0 0 0 0 0 0 5 5 5
row 0 3 3 3 0 0 0 5 5 5
row 0 3 0 3 0 0 0 0 0 0
row 0 3 3 3 0 0 2 2 2 0
row 0 0 0 0 0 0 2 0 2 0
row 0 0 0 0 0 0 2 2 2 0
layer sketch
row 1 1 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1
"""


def solve(case):
    lib = oracle("gridline", case["fixtures"]["gridline"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, m, layer, w, h = lines[0].split()
    out = []
    try:
        has = c.gl_has_layer(m, layer)
    except lib.NotFound:
        c.gl_create_map(m, int(w), int(h))
        out.append("new map")
        has = False
    if not has:
        c.gl_add_layer(m, layer, 0)
        out.append("new layer")
    extent = None
    for line in lines[1:]:
        f = line.split()
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "dot":
                out.append(f"was {c.gl_set(m, layer, lib.Point(n[0], n[1]), n[2])}")
            elif f[0] == "rect":
                x0, y0, x1, y1, v = n
                r = lib.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)
                out.append(f"changed {c.gl_fill_rect(m, layer, r, v)}")
            elif f[0] == "frame":
                x0, y0, x1, y1, v = n
                pts = [lib.Point(x0, y0), lib.Point(x1, y0), lib.Point(x1, y1), lib.Point(x0, y1), lib.Point(x0, y0)]
                out.append(f"changed {c.gl_fill_line(m, layer, pts, v)}")
            elif f[0] == "line":
                pts = [lib.Point(n[i], n[i + 1]) for i in range(0, len(n) - 1, 2)]
                out.append(f"changed {c.gl_fill_line(m, layer, pts, n[-1])}")
            elif f[0] == "flood":
                out.append(f"changed {c.gl_flood(m, layer, lib.Point(n[0], n[1]), n[2])}")
            elif f[0] in ("swap", "show"):
                if extent is None:
                    extent = c.gl_extent(m)
                cells = c.gl_read_rect(m, layer, extent)
                if f[0] == "show":
                    for y in range(extent.h):
                        out.append(" ".join(str(v) for v in cells[y * extent.w:(y + 1) * extent.w]))
                else:
                    a, b = n
                    swapped = [b if v == a else a if v == b else v for v in cells]
                    out.append(f"changed {c.gl_write_rect(m, layer, extent, swapped)}")
        except lib.OutOfBounds:
            out.append("outside")
        except lib.Locked:
            out.append("locked")
        except lib.Invalid:
            out.append("invalid")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"gridline": c._dump()}, "calls": {"gridline": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"gridline": fixture}}


def public():
    return [
        _case("canvas wall paint 1 1\nflood 2 2 7\nframe 1 1 3 3 4\nswap 4 2\ndot 0 0 9\nshow\n"),
        _case("canvas board ink 6 4\nline 0 0 5 3 0 3 8\nrect 4 0 2 1 6\nflood 5 3 1\nshow\nswap 0 1\nshow\n"),
        _case("canvas wall paint 1 1\nrect 6 0 8 1 9\ndot 10 2 1\ndot 9 5 1000000000\nframe 0 0 9 5 1\nswap 5 0\nline 4 2 4 2 6\n"),
        _case("canvas wall sketch 1 1\nrect 0 0 9 5 0\nframe 2 1 2 4 3\nline 0 5 9 0 2\nflood 0 0 4\nshow\n"),
        _case("canvas wall fresh 1 1\ndot 3 3 -4\nflood 0 0 1\nswap 1 -4\nshow\n"),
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

_NAMES = ["wall", "board", "mural", "slab", "panel"]
_LAYERS = ["paint", "ink", "sketch", "glaze"]


def _coord(rng, n):
    return rng.randrange(n) if rng.random() < 0.92 else rng.choice([-1, n, n + 2, -4])


def hidden(rng):
    cases = []
    for k in range(40):
        maps = {}
        for name in rng.sample(_NAMES, rng.randint(1, 3)):
            w, h = rng.randint(1, 64 if k >= 30 else 20), rng.randint(1, 64 if k >= 30 else 16)
            layers = {lname: _cells(rng, w, h, [0, 1, 2, 3], rng.randint(0, 12))
                      for lname in rng.sample(_LAYERS, rng.randint(1, 3))}
            locks = []
            for i in range(rng.choice([0, 0, 1, 2, 4])):
                x, y = rng.randrange(w), rng.randrange(h)
                locks.append((i + 1, x, y, rng.randint(1, w - x), rng.randint(1, h - y)))
            maps[name] = (w, h, locks, layers)
        if rng.random() < 0.2:
            name, layer = rng.choice(["fresh", "canvas"]), rng.choice(_LAYERS)
            w, h = rng.randint(1, 30), rng.randint(1, 30)
        else:
            name = rng.choice(sorted(maps))
            w, h = maps[name][0], maps[name][1]
            layer = rng.choice(_LAYERS)
        lines = [f"canvas {name} {layer} {rng.randint(1, 64)} {rng.randint(1, 64)}" if name in maps
                 else f"canvas {name} {layer} {w} {h}"]
        for _ in range(rng.randint(4, 30 if k < 30 else 120)):
            op = rng.choices(["dot", "rect", "frame", "line", "flood", "swap", "show"], [6, 5, 4, 4, 4, 2, 1])[0]
            v = rng.choice([0, 1, 2, 3, 4, 5, rng.randint(-999999999, 999999999)])
            if rng.random() < 0.03:
                v = rng.choice([1000000000, -1000000000])
            if op == "dot" or op == "flood":
                lines.append(f"{op} {_coord(rng, w)} {_coord(rng, h)} {v}")
            elif op in ("rect", "frame"):
                lines.append(f"{op} {_coord(rng, w)} {_coord(rng, h)} {_coord(rng, w)} {_coord(rng, h)} {v}")
            elif op == "line":
                pts = " ".join(f"{_coord(rng, w)} {_coord(rng, h)}" for _ in range(rng.randint(1, 6)))
                lines.append(f"line {pts} {v}")
            elif op == "swap":
                lines.append(f"swap {rng.randint(0, 5)} {rng.randint(0, 5)}")
            else:
                lines.append("show")
        if rng.random() < 0.7:
            lines.append("show")
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps)))
    return cases
