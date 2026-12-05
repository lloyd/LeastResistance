from lr.libs import oracle

FIXTURE = """map atlas 8 6
lock 1 0 0 2 2
lock 3 6 4 2 2
layer base
row 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1
row 1 1 2 2 2 2 1 1
row 1 1 2 2 2 2 1 1
row 1 1 1 1 1 1 1 1
row 1 1 1 1 1 1 1 1
layer roads
row 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0
row 7 7 7 7 7 7 7 7
row 0 0 0 7 0 0 0 0
row 0 0 0 7 0 0 0 0
row 0 0 0 7 0 0 0 0
layer trees
row 0 0 0 0 0 0 0 0
row 0 4 0 0 0 4 4 0
row 0 0 0 0 0 0 0 0
row 0 0 0 0 0 0 0 0
row 4 0 0 0 0 4 0 0
row 0 0 0 0 0 4 0 4
map tiny 2 2
layer only
row 5 6
row 7 8
"""


def _rect(lib, x0, y0, x1, y1):
    return lib.Rect(min(x0, x1), min(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1)


def _corners(r):
    return f"{r.x} {r.y} {r.x + r.w - 1} {r.y + r.h - 1}"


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
    for line in lines[1:]:
        f = line.split()
        try:
            if f[0] == "new":
                c.gl_add_layer(m, f[1], int(f[2]))
                out.append("ok")
            elif f[0] == "dup":
                c.gl_clone_layer(m, f[1], f[2])
                out.append("ok")
            elif f[0] == "rename":
                c.gl_rename_layer(m, f[1], f[2])
                out.append("ok")
            elif f[0] == "drop":
                c.gl_drop_layer(m, f[1])
                out.append("ok")
            elif f[0] == "layers":
                out.append(" ".join(["layers"] + c.gl_layers(m)))
            elif f[0] in ("stamp", "copy"):
                x0, y0, x1, y1, x, y = (int(v) for v in f[2:6] + f[7:9])
                r, at = _rect(lib, x0, y0, x1, y1), lib.Point(x, y)
                if f[0] == "stamp":
                    n = c.gl_stamp(m, f[1], r, f[6], at, 0)
                else:
                    n = c.gl_copy_rect(m, f[1], r, f[6], at)
                out.append(f"changed {n}")
            elif f[0] == "lock":
                out.append(f"lock {c.gl_lock(m, _rect(lib, *(int(v) for v in f[1:5])))}")
            elif f[0] == "unlock":
                c.gl_unlock(m, int(f[1]))
                out.append("ok")
            elif f[0] == "locks":
                held = c.gl_locks(m)
                out.extend(f"{i} {_corners(r)}" for i, r in held)
                out.append(f"locks {len(held)}")
            elif f[0] == "flatten":
                c.gl_clone_layer(m, f[2], f[1])
                total = 0
                try:
                    for src in f[3:]:
                        total += c.gl_stamp(m, src, extent, f[1], lib.Point(0, 0), 0)
                except lib.Error:
                    c.gl_drop_layer(m, f[1])
                    raise
                out.append(f"changed {total}")
        except lib.NotFound:
            out.append("missing")
        except lib.Conflict:
            out.append("exists")
        except lib.Full:
            out.append("full")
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
        _case("map atlas\nlayers\nflatten view base roads trees\nlocks\nunlock 3\nunlock 1\nflatten view base roads trees\nlayers\n"),
        _case("map atlas\nnew water 0\nstamp roads 0 2 7 5 water 0 0\ncopy trees 7 5 4 3 water 4 3\nlock 2 2 3 3\nstamp base 2 2 5 3 water 2 2\nlocks\n"),
        _case("map atlas\ndup base trees\ndup base old\nrename old Old\nrename old roads\ndrop base\nflatten view roads base\nlayers\n"),
        _case("map tiny\ncopy only 0 0 0 0 only 1 1\nstamp only 0 0 1 1 only 1 0\nlock 0 0 1 1\nlock 1 1 1 1\nunlock 1\nlocks\nnew deep 1000000000\n"),
        _case("map nowhere\nlayers\n"),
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

_LAYERS = ["base", "roads", "trees", "water", "fog", "ore", "sand", "view"]


def hidden(rng):
    cases = []
    for k in range(40):
        maps = {}
        for name in rng.sample(["atlas", "tiny", "realm", "plot"], rng.randint(1, 2)):
            w, h = rng.randint(1, 64 if k >= 30 else 16), rng.randint(1, 64 if k >= 30 else 12)
            names = rng.sample(_LAYERS, rng.randint(1, 4))
            layers = {ln: _cells(rng, w, h, [0, 0, 0, 1, 2, 3], rng.randint(0, 10)) for ln in names}
            locks = []
            for i in sorted(rng.sample(range(1, 9), rng.choice([0, 1, 2, 3]))):
                x, y = rng.randrange(w), rng.randrange(h)
                locks.append((i, x, y, rng.randint(1, max(1, (w - x) // 2)), rng.randint(1, max(1, (h - y) // 2))))
            maps[name] = (w, h, locks, layers)
        name = rng.choice(sorted(maps)) if rng.random() < 0.95 else "nowhere"
        w, h = (maps[name][0], maps[name][1]) if name in maps else (4, 4)

        known = sorted(maps[name][3]) if name in maps else []

        def lay():
            r = rng.random()
            if r < 0.03:
                return rng.choice(["Bad", "x" * 17])
            return rng.choice(known) if known and r < 0.7 else rng.choice(_LAYERS)

        def xy(n):
            return rng.randrange(n) if rng.random() < 0.93 else rng.choice([-1, n, n + 1])

        lines = [f"map {name}"]
        for _ in range(rng.randint(4, 30 if k < 30 else 120)):
            op = rng.choices(["new", "dup", "rename", "drop", "layers", "stamp", "copy", "lock", "unlock", "locks", "flatten"],
                             [3, 3, 2, 2, 2, 6, 4, 3, 2, 2, 4])[0]
            if op == "new":
                lines.append(f"new {lay()} {rng.choice([0, 1, 2, rng.randint(-9, 9), 1000000000])}")
            elif op in ("dup", "rename"):
                lines.append(f"{op} {lay()} {lay()}")
            elif op == "drop":
                lines.append(f"drop {lay()}")
            elif op in ("stamp", "copy"):
                x0, y0 = xy(w), xy(h)
                x1, y1 = (min(w - 1, max(0, x0 + rng.randint(-4, 4))), min(h - 1, max(0, y0 + rng.randint(-3, 3))))
                lines.append(f"{op} {lay()} {x0} {y0} {x1} {y1} {lay()} {xy(w)} {xy(h)}")
            elif op == "lock":
                x0, y0 = xy(w), xy(h)
                lines.append(f"lock {x0} {y0} {min(w - 1, x0 + rng.randint(0, 3))} {min(h - 1, y0 + rng.randint(0, 3))}")
            elif op == "unlock":
                lines.append(f"unlock {rng.randint(1, 9)}")
            elif op == "flatten":
                lines.append(" ".join(["flatten", rng.choice(_LAYERS)] + [lay() for _ in range(rng.randint(1, 4))]))
            else:
                lines.append(op)
        cases.append(_case("".join(x + "\n" for x in lines), _fixture(maps)))
    return cases
