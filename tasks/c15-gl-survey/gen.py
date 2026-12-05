from lr.libs import oracle

FIXTURE = """map yard 12 8
lock 1 9 0 3 2
layer height
row 1 1 2 2 3 3 3 2 1 1 1 1
row 1 2 2 3 4 5 4 3 2 1 1 1
row 1 2 3 4 6 7 6 4 3 2 1 1
row 1 2 3 5 7 9 7 5 3 2 1 1
row 1 2 3 4 6 7 6 4 3 2 1 1
row 1 1 2 3 4 5 4 3 2 1 1 1
row 1 1 1 2 2 3 2 2 1 1 1 1
row 1 1 1 1 1 1 1 1 1 1 1 1
layer walls
row 0 0 0 0 0 0 0 0 0 0 0 0
row 0 1 1 1 1 0 0 0 0 1 0 0
row 0 1 0 0 1 0 0 0 0 1 0 0
row 0 1 0 0 1 0 1 1 1 1 0 0
row 0 1 1 0 1 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 1 1 1 1 0
row 0 1 1 1 1 1 0 1 0 0 0 0
row 0 0 0 0 0 0 0 1 0 2 2 0
map pond 5 4
layer depth
row 4 4 4 4 4
row 4 0 0 7 4
row 4 0 7 7 4
row 4 4 4 4 4
"""


def _rect(lib, x0, y0, x1, y1):
    return lib.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def _corners(r):
    return f"{r.x} {r.y} {r.x + r.w - 1} {r.y + r.h - 1}"


def solve(case):
    lib = oracle("gridline", case["fixtures"]["gridline"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, m, layer = lines[0].split()
    out = []
    try:
        has = c.gl_has_layer(m, layer)
    except lib.NotFound:
        has = None
        out.append("no map")
    if has is False:
        out.append("no layer")
    for line in lines[1:] if has else []:
        f = line.split()
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "at":
                out.append(str(c.gl_get(m, layer, lib.Point(n[0], n[1]))))
            elif f[0] == "box":
                r = _rect(lib, *n)
                s = c.gl_sum(m, layer, r)
                lo, hi = c.gl_extrema(m, layer, r)
                out.append(f"sum {s} min {lo} max {hi}")
            elif f[0] == "where":
                try:
                    out.append(_corners(c.gl_bounds(m, layer, n[0])))
                except lib.NotFound:
                    out.append("none")
            elif f[0] == "region":
                p = lib.Point(n[0], n[1])
                size = c.gl_region_size(m, layer, p)
                out.append(f"{size} in {_corners(c.gl_region_bounds(m, layer, p))}")
            elif f[0] == "sight":
                try:
                    hit = c.gl_first_hit(m, layer, lib.Point(n[0], n[1]), lib.Point(n[2], n[3]), n[4])
                    out.append(f"blocked at {hit.x} {hit.y}")
                except lib.NotFound:
                    out.append("clear")
            elif f[0] == "cost":
                pts = [lib.Point(n[i], n[i + 1]) for i in range(0, len(n), 2)]
                out.append(str(c.gl_path_cost(m, layer, pts)))
        except lib.OutOfBounds:
            out.append("outside")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"gridline": c._dump()}, "calls": {"gridline": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"gridline": fixture}}


def public():
    return [
        _case("survey yard height\nat 5 3\nbox 3 1 6 4\nwhere 9\nregion 0 0\nsight 0 3 11 3 6\ncost 0 0 5 3 5 7\n"),
        _case("survey yard walls\nsight 0 0 11 7 1\nsight 11 7 0 0 1\nregion 2 2\nwhere 2\nwhere 3\nat 12 0\nbox 11 7 0 0\n"),
        _case("survey pond depth\nregion 1 1\nregion 2 2\nbox 4 3 1 0\ncost 0 0 4 0 4 3 0 3 0 0\nsight 2 2 2 2 0\n"),
        _case("survey yard roads\nat 0 0\n"),
        _case("survey moat depth\nat 0 0\n"),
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

_NAMES = ["yard", "moor", "keep", "delta", "isle", "ridge"]
_LAYERS = ["height", "walls", "soil", "fog", "ore"]


def _store(rng):
    maps = {}
    for name in rng.sample(_NAMES, rng.randint(1, 3)):
        w, h = rng.choice([(rng.randint(1, 16), rng.randint(1, 16)), (rng.randint(8, 64), rng.randint(8, 64))])
        layers = {}
        for lname in rng.sample(_LAYERS, rng.randint(1, 3)):
            palette = rng.choice([[0, 1], [0, 0, 0, 1, 2], list(range(1, 10)), [-5, 0, 5, 100, 999999999, -999999999]])
            layers[lname] = _cells(rng, w, h, palette, rng.randint(0, w * h // 6 + 2))
        maps[name] = (w, h, [], layers)
    return maps


def _coord(rng, n):
    return rng.randrange(n) if rng.random() < 0.93 else rng.choice([-1, n, n + 3, -7])


def hidden(rng):
    cases = []
    for k in range(40):
        maps = _store(rng)
        name = rng.choice(sorted(maps))
        w, h, _, layers = maps[name]
        layer = rng.choice(sorted(layers))
        r = rng.random()
        if r < 0.05:
            name = "nowhere"
        elif r < 0.1:
            layer = "missing"
        lines = [f"survey {name} {layer}"]
        vals = sorted(set(layers[rng.choice(sorted(layers))]))
        for _ in range(rng.randint(5, 40 if k < 30 else 300)):
            op = rng.choice(["at", "box", "where", "region", "sight", "cost"])
            if op == "at" or op == "region":
                lines.append(f"{op} {_coord(rng, w)} {_coord(rng, h)}")
            elif op == "box":
                lines.append(f"box {_coord(rng, w)} {_coord(rng, h)} {_coord(rng, w)} {_coord(rng, h)}")
            elif op == "where":
                v = rng.choice(vals) if rng.random() < 0.8 else rng.randint(-3, 12)
                lines.append(f"where {v}")
            elif op == "sight":
                t = rng.choice(vals) if rng.random() < 0.8 else rng.randint(-3, 12)
                lines.append(f"sight {_coord(rng, w)} {_coord(rng, h)} {_coord(rng, w)} {_coord(rng, h)} {t}")
            else:
                pts = [f"{_coord(rng, w)} {_coord(rng, h)}" for _ in range(rng.randint(1, 8))]
                lines.append("cost " + " ".join(pts))
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps)))
    return cases
