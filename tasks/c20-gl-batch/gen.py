from lr.libs import oracle

FIXTURE = """map farm 8 6
lock 1 0 5 3 1
layer crops
row 0 0 0 0 0 0 0 0
row 0 1 1 1 0 2 2 0
row 0 1 1 1 0 2 2 0
row 0 0 0 0 0 0 0 0
row 3 3 0 0 0 0 0 0
row 3 3 3 0 0 0 0 0
layer water
row 0 0 0 0 0 0 0 9
row 0 0 0 0 0 0 0 9
row 0 0 0 0 0 0 9 9
row 0 0 0 0 0 9 9 0
row 0 0 0 0 9 9 0 0
row 0 0 0 9 9 0 0 0
busy farm crops 3
busy farm crops 6
busy farm crops 7
busy farm crops 8
busy farm water 2
"""

TRIES = 3


def _rect(lib, x0, y0, x1, y1):
    return lib.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def _apply(lib, c, m, layer, f):
    """One batch command as a single write call; the number of cells it changed."""
    n = [int(v) for v in f[1:]]
    if f[0] == "set":
        return int(c.gl_set(m, layer, lib.Point(n[0], n[1]), n[2]) != n[2])
    if f[0] == "fill":
        return c.gl_fill_rect(m, layer, _rect(lib, *n[:4]), n[4])
    if f[0] == "flood":
        return c.gl_flood(m, layer, lib.Point(n[0], n[1]), n[2])
    if f[0] == "recolor":
        return c.gl_replace(m, layer, _rect(lib, *n[:4]), n[4], n[5])
    if f[0] == "bump":
        return c.gl_shift(m, layer, _rect(lib, *n[:4]), n[4])
    if f[0] == "paste":
        return c.gl_copy_rect(m, layer, _rect(lib, *n[:4]), layer, lib.Point(n[4], n[5]))
    pts = [lib.Point(n[i], n[i + 1]) for i in range(0, len(n) - 1, 2)]
    return c.gl_fill_line(m, layer, pts, n[-1])


def solve(case):
    lib = oracle("gridline", case["fixtures"]["gridline"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    m = lines[0].split()[1]
    out = []
    try:
        extent = c.gl_extent(m)
    except lib.NotFound:
        out.append("no map")
        lines = lines[:1]
    i = 1
    while i < len(lines):
        layer = lines[i].split()[1]
        j = i + 1
        while lines[j] != "end":
            j += 1
        body, i = [ln.split() for ln in lines[i + 1:j]], j + 1
        scratch = layer + "_undo"
        try:
            c.gl_clone_layer(m, layer, scratch)
        except lib.NotFound:
            out.append("no layer")
            continue
        total, failed = 0, None
        for k, f in enumerate(body, 1):
            for t in range(TRIES):
                try:
                    total += _apply(lib, c, m, layer, f)
                    break
                except lib.Busy:
                    if t == TRIES - 1:
                        failed = (k, "busy")
                except lib.Error as e:
                    failed = (k, {"out_of_bounds": "outside"}.get(e.kind, e.kind))
                    break
            if failed:
                break
        if failed:
            c.gl_drop_layer(m, layer)
            c.gl_rename_layer(m, scratch, layer)
            out.append(f"undone at {failed[0]} {failed[1]}")
        else:
            c.gl_drop_layer(m, scratch)
            out.append(f"done {total}")
    if out != ["no map"]:
        for layer in c.gl_layers(m):
            out.append(f"{layer} {c.gl_sum(m, layer, extent)}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"gridline": c._dump()}, "calls": {"gridline": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"gridline": fixture}}


def public():
    return [
        _case("map farm\nbegin crops\nfill 1 1 3 2 4\nset 0 0 4\nset 0 0 4\nend\nbegin water\nflood 0 0 1\nend\nbegin water\nline 0 0 7 0 7 5 2\nend\n"),
        _case("map farm\nbegin crops\nset 7 0 5\nset 7 1 5\nflood 7 2 6\nend\nbegin crops\nset 7 0 5\npaste 1 1 3 2 4 3\nend\n"),
        _case("map farm\nbegin water\nbump 0 0 7 4 1\nrecolor 0 0 7 5 9 0\nend\nbegin hay\nset 0 0 1\nend\nbegin crops\npaste 0 0 2 1 6 5\nend\nbegin crops\nend\n"),
        _case("map farm\nbegin crops\nfill 0 0 7 0 5\nbump 0 0 7 0 999999999\nend\nbegin crops\nset 8 0 1\nend\n"),
        _case("map barn\nbegin crops\nset 0 0 1\nend\n"),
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

_LAYERS = ["crops", "water", "soil", "hay"]


def _busy(rng, name, layers):
    out = []
    for layer in layers:
        density = rng.choice([0.0, 0.1, 0.25, 0.5])
        k = 1
        while k <= 300:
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
            locks.append((i + 1, x, y, rng.randint(1, max(1, (w - x) // 3)), rng.randint(1, max(1, (h - y) // 3))))
        maps = {"farm": (w, h, locks, layers)}
        name = "farm" if rng.random() < 0.96 else "barn"

        def xy(n):
            return rng.randrange(n) if rng.random() < 0.96 else rng.choice([-1, n])

        def box():
            x0, y0 = xy(w), xy(h)
            return f"{x0} {y0} {min(w - 1, x0 + rng.randint(-2, 4))} {min(h - 1, y0 + rng.randint(-2, 3))}"

        lines = [f"map {name}"]
        for _ in range(rng.randint(2, 8 if k < 30 else 30)):
            lines.append(f"begin {rng.choice(names) if rng.random() < 0.93 else rng.choice(_LAYERS)}")
            for _ in range(rng.choice([0, 1, 2, 3, 4, 6])):
                op = rng.choices(["set", "fill", "flood", "recolor", "bump", "paste", "line"], [5, 4, 2, 2, 2, 2, 2])[0]
                v = rng.choice([0, 1, 2, 3, 4])
                if op in ("set", "flood"):
                    lines.append(f"{op} {xy(w)} {xy(h)} {v}")
                elif op == "fill":
                    lines.append(f"fill {box()} {v}")
                elif op == "recolor":
                    lines.append(f"recolor {box()} {rng.randint(0, 3)} {v}")
                elif op == "bump":
                    lines.append(f"bump {box()} {rng.choice([1, -1, 3]) if rng.random() < 0.95 else 999999999}")
                elif op == "paste":
                    lines.append(f"paste {box()} {xy(w)} {xy(h)}")
                else:
                    pts = " ".join(f"{xy(w)} {xy(h)}" for _ in range(rng.randint(1, 4)))
                    lines.append(f"line {pts} {v}")
            lines.append("end")
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps, _busy(rng, "farm", names))))
    return cases
