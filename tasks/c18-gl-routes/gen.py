from lr.libs import oracle

FIXTURE = """map maze 10 7
lock 1 8 5 2 2
layer floor
row 1 1 1 9 1 1 1 1 1 1
row 1 9 1 9 1 9 9 9 2 1
row 1 9 1 1 1 1 1 9 2 1
row 1 9 9 9 9 9 1 9 2 1
row 1 1 1 3 3 9 1 1 1 1
row 9 9 1 9 3 9 9 9 9 1
row 1 1 1 9 1 1 1 1 1 1
layer marks
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0 0 7
"""


def solve(case):
    lib = oracle("gridline", case["fixtures"]["gridline"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    _, m, layer, wall, trail = lines[0].split()
    wall = int(wall)
    out = []
    try:
        if not c.gl_has_layer(m, layer):
            out.append("no layer")
            lines = lines[:1]
        elif not c.gl_has_layer(m, trail):
            c.gl_add_layer(m, trail, 0)
            out.append("new trail")
    except lib.NotFound:
        out.append("no map")
        lines = lines[:1]
    extent = None
    for line in lines[1:]:
        f = line.split()
        n = [int(v) for v in f[1:]]
        try:
            if f[0] == "dist":
                a, b = lib.Point(n[0], n[1]), lib.Point(n[2], n[3])
                d = [c.gl_distance(a, b, k) for k in ("manhattan", "chebyshev", "euclid2")]
                out.append("manhattan {} chebyshev {} euclid2 {}".format(*d))
                continue
            if f[0] == "trail":
                if extent is None:
                    extent = c.gl_extent(m)
                out.append(f"trail {extent.w * extent.h - c.gl_count(m, trail, extent, 0)}")
                continue
            a, b = lib.Point(n[0], n[1]), lib.Point(n[2], n[3])
            if f[0] == "steps":
                out.append(str(c.gl_steps(m, layer, a, b, wall)))
            elif f[0] == "look":
                try:
                    p = c.gl_first_hit(m, layer, a, b, wall)
                    out.append(f"hit {p.x} {p.y}")
                except lib.NotFound:
                    out.append("clear")
            elif f[0] == "walk":
                route = c.gl_route(m, layer, a, b, wall)
                head = f"steps {len(route) - 1} cost {c.gl_path_cost(m, layer, route)}"
                try:
                    out.append(f"{head} marked {c.gl_fill_line(m, trail, route, n[4])}")
                except lib.Locked:
                    out.append(f"{head} locked")
        except lib.OutOfBounds:
            out.append("outside")
        except lib.Unreachable:
            out.append("unreachable")
        except lib.Invalid:
            out.append("invalid")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"gridline": c._dump()}, "calls": {"gridline": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"gridline": fixture}}


def public():
    return [
        _case("map maze floor 9 marks\nsteps 0 0 9 6\nwalk 0 0 9 6 1\nlook 0 0 9 6\nlook 9 6 0 0\ntrail\n"),
        _case("map maze floor 9 path\nwalk 2 2 6 4 5\nwalk 6 4 2 2 6\nsteps 0 0 3 0\nsteps 4 4 4 2\ndist 0 0 -3 4\ntrail\n"),
        _case("map maze floor 4 marks\nwalk 0 4 4 4 2\nwalk 4 6 9 2 3\nsteps 1 1 1 1\nlook 0 0 10 0\ndist 0 0 1000001 0\ntrail\n"),
        _case("map maze floor 2 marks\nwalk 0 0 2 6 1\nsteps 0 0 6 2\nlook 0 0 8 1\n"),
        _case("map maze rocks 9 marks\nsteps 0 0 1 0\n"),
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


def _maze(rng, w, h):
    cells = [rng.choice([1, 1, 1, 2, 3]) for _ in range(w * h)]
    for _ in range(rng.randint(0, w * h // 14 + 1)):
        x, y = rng.randrange(w), rng.randrange(h)
        if rng.random() < 0.5:
            for xx in range(x, min(w, x + rng.randint(1, 8))):
                cells[y * w + xx] = 9
        else:
            for yy in range(y, min(h, y + rng.randint(1, 8))):
                cells[yy * w + x] = 9
    return cells


def hidden(rng):
    cases = []
    for k in range(40):
        w, h = rng.randint(2, 64 if k >= 30 else 20), rng.randint(2, 64 if k >= 30 else 16)
        layers = {"floor": _maze(rng, w, h)}
        if rng.random() < 0.6:
            layers["marks"] = _cells(rng, w, h, [0, 0, 0, 0, 1, 5], rng.randint(0, 6))
        locks = []
        for i in range(rng.choice([0, 0, 1, 2])):
            x, y = rng.randrange(w), rng.randrange(h)
            locks.append((i + 1, x, y, rng.randint(1, min(4, w - x)), rng.randint(1, min(4, h - y))))
        maps = {"grid": (w, h, locks, layers)}
        r = rng.random()
        head = ("grid", "floor") if r < 0.94 else ("grid", "rocks") if r < 0.97 else ("cave", "floor")
        wall = rng.choice([9, 9, 9, 9, 3])
        trail = rng.choice(["marks", "marks", "path"])
        lines = [f"map {head[0]} {head[1]} {wall} {trail}"]

        def xy():
            if rng.random() < 0.05:
                return f"{rng.choice([-1, w])} {rng.randrange(h)}"
            return f"{rng.randrange(w)} {rng.randrange(h)}"

        for _ in range(rng.randint(4, 25 if k < 30 else 80)):
            op = rng.choices(["steps", "walk", "look", "dist", "trail"], [4, 6, 3, 2, 1])[0]
            if op == "walk":
                lines.append(f"walk {xy()} {xy()} {rng.randint(1, 9)}")
            elif op == "dist":
                c = [rng.randint(-100, 100) for _ in range(4)]
                if rng.random() < 0.1:
                    c[rng.randrange(4)] = rng.choice([1000001, -1000001, 999999])
                lines.append("dist " + " ".join(map(str, c)))
            elif op == "trail":
                lines.append("trail")
            else:
                lines.append(f"{op} {xy()} {xy()}")
        lines.append("trail")
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps)))
    return cases
