"""gridline: named maps of integer layers. See gridline.md."""
import re
from collections import deque
from itertools import pairwise
from typing import NamedTuple

_FIXTURE = "gridline_fixture.txt"
_STATE = "gridline_state.txt"
_NAME = re.compile(r"[a-z0-9_]{1,16}")
_VMAX = 999999999
_CMAX = 1000000
_DIM_MAX = 64
_MAPS_MAX = 16
_LAYERS_MAX = 16
_LOCKS_MAX = 64
_LINE_MAX = 4096


class Point(NamedTuple):
    x: int
    y: int


class Rect(NamedTuple):
    x: int
    y: int
    w: int
    h: int


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class OutOfBounds(Error):
    kind = "out_of_bounds"


class Busy(Error):
    kind = "busy"


class Locked(Error):
    kind = "locked"


class Unreachable(Error):
    kind = "unreachable"


class Full(Error):
    kind = "full"


class _Map:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.layers = {}
        self.locks = {}


def _int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _name(s):
    if not isinstance(s, str) or not _NAME.fullmatch(s):
        raise Invalid(f"bad name {s!r}")


def _value(v):
    if not _int(v) or not -_VMAX <= v <= _VMAX:
        raise Invalid(f"bad value {v!r}")


def _point(p):
    if not isinstance(p, tuple) or len(p) != 2 or not all(_int(c) for c in p):
        raise Invalid(f"bad point {p!r}")
    return Point(*p)


def _rect(r):
    if not isinstance(r, tuple) or len(r) != 4 or not all(_int(c) for c in r):
        raise Invalid(f"bad rect {r!r}")
    r = Rect(*r)
    if r.w < 1 or r.h < 1:
        raise Invalid(f"bad rect {r!r}")
    return r


def _line(pts):
    if not isinstance(pts, (list, tuple)) or not 1 <= len(pts) <= _LINE_MAX:
        raise Invalid("bad polyline")
    return [_point(p) for p in pts]


def _segment(a, b):
    x0, y0, x1, y1 = a.x, a.y, b.x, b.y
    dx, dy = abs(x1 - x0), -abs(y1 - y0)
    sx = 1 if x0 < x1 else -1
    sy = 1 if y0 < y1 else -1
    err = dx + dy
    out = []
    while True:
        out.append(Point(x0, y0))
        if x0 == x1 and y0 == y1:
            return out
        e2 = 2 * err
        if e2 >= dy:
            err += dy
            x0 += sx
        if e2 <= dx:
            err += dx
            y0 += sy


def _cells_of(pts):
    """The polyline's cells, or Invalid once it passes the cell limit; the
    length is known from the points before anything is traced."""
    n = 1 + sum(max(abs(b.x - a.x), abs(b.y - a.y)) for a, b in pairwise(pts))
    if n > _LINE_MAX:
        raise Invalid("polyline has too many cells")
    out = [pts[0]]
    for a, b in pairwise(pts):
        out.extend(_segment(a, b)[1:])
    return out


def _coord(p):
    if not all(-_CMAX <= c <= _CMAX for c in p):
        raise Invalid(f"coordinate out of range {p!r}")


def _region(m, cells, seed):
    want = cells[seed.y * m.w + seed.x]
    seen = {seed.y * m.w + seed.x}
    todo = [seed.y * m.w + seed.x]
    while todo:
        i = todo.pop()
        x, y = i % m.w, i // m.w
        for nx, ny in ((x, y - 1), (x + 1, y), (x, y + 1), (x - 1, y)):
            j = ny * m.w + nx
            if 0 <= nx < m.w and 0 <= ny < m.h and j not in seen and cells[j] == want:
                seen.add(j)
                todo.append(j)
    return sorted(seen)


def _cover(idx, m):
    xs = [i % m.w for i in idx]
    ys = [i // m.w for i in idx]
    return Rect(min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1)


def _rect_idx(m, r):
    return [y * m.w + x for y in range(r.y, r.y + r.h) for x in range(r.x, r.x + r.w)]


def _bfs(m, cells, a, b, wall):
    """Predecessors from a breadth-first search out of a, or None when b
    cannot be reached."""
    ia, ib = a.y * m.w + a.x, b.y * m.w + b.x
    if cells[ia] >= wall or cells[ib] >= wall:
        return None
    prev = {ia: -1}
    q = deque([ia])
    while q:
        i = q.popleft()
        if i == ib:
            return prev
        x, y = i % m.w, i // m.w
        for nx, ny in ((x, y - 1), (x + 1, y), (x, y + 1), (x - 1, y)):
            j = ny * m.w + nx
            if 0 <= nx < m.w and 0 <= ny < m.h and j not in prev and cells[j] < wall:
                prev[j] = i
                q.append(j)
    return None


def _parse(text):
    maps, busy = {}, set()
    m = cells = None
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "map":
            m = maps[f[1]] = _Map(int(f[2]), int(f[3]))
        elif f[0] == "lock":
            m.locks[int(f[1])] = Rect(*map(int, f[2:6]))
        elif f[0] == "layer":
            cells = m.layers[f[1]] = []
        elif f[0] == "row":
            cells.extend(int(v) for v in f[1:])
        elif f[0] == "busy":
            busy.add((f[1], f[2], int(f[3])))
    return maps, busy


class Client:
    def __init__(self, fixture, save):
        self._maps, self._busy = _parse(fixture)
        self._attempts = {}
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = []
        for name in sorted(self._maps):
            m = self._maps[name]
            out.append(f"map {name} {m.w} {m.h}")
            for i in sorted(m.locks):
                r = m.locks[i]
                out.append(f"lock {i} {r.x} {r.y} {r.w} {r.h}")
            for lname in sorted(m.layers):
                cells = m.layers[lname]
                out.append(f"layer {lname}")
                text = list(map(str, cells))
                for y in range(m.h):
                    out.append("row " + " ".join(text[y * m.w:(y + 1) * m.w]))
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    def _map(self, mapname):
        if mapname not in self._maps:
            raise NotFound(f"no map {mapname}")
        return self._maps[mapname]

    @staticmethod
    def _layer(m, mapname, layer):
        if layer not in m.layers:
            raise NotFound(f"no layer {layer} in {mapname}")
        return m.layers[layer]

    def _open(self, mapname, layer):
        m = self._map(mapname)
        return m, self._layer(m, mapname, layer)

    @staticmethod
    def _inside(m, p):
        if not (0 <= p.x < m.w and 0 <= p.y < m.h):
            raise OutOfBounds(f"point {tuple(p)} outside the map")

    @staticmethod
    def _inside_rect(m, r):
        if not (0 <= r.x and r.w <= m.w and r.x <= m.w - r.w and 0 <= r.y and r.h <= m.h and r.y <= m.h - r.h):
            raise OutOfBounds(f"rect {tuple(r)} outside the map")

    def _write(self, mapname, layer, m, cells, idx, vals):
        """The shared tail of every write: the attempt, busy, locks, then the cells."""
        key = (mapname, layer)
        self._attempts[key] = self._attempts.get(key, 0) + 1
        if (mapname, layer, self._attempts[key]) in self._busy:
            raise Busy(f"layer {layer} is busy")
        for i in idx:
            x, y = i % m.w, i // m.w
            for r in m.locks.values():
                if r.x <= x < r.x + r.w and r.y <= y < r.y + r.h:
                    raise Locked(f"cell {x} {y} is locked")
        changed = set()
        for i, v in zip(idx, vals, strict=True):
            if cells[i] != v:
                changed.add(i)
            cells[i] = v
        return len(changed)

    def @@gl_create_map(self, «mapname, width, height»):
        def go():
            _name(mapname)
            for d in (width, height):
                if not _int(d) or not 1 <= d <= _DIM_MAX:
                    raise Invalid(f"bad size {d!r}")
            if mapname in self._maps:
                raise Conflict(f"map {mapname} exists")
            if len(self._maps) >= _MAPS_MAX:
                raise Full("too many maps")
            self._maps[mapname] = _Map(width, height)
        return self._run(go)

    def @@gl_drop_map(self, «mapname»):
        def go():
            _name(mapname)
            self._map(mapname)
            del self._maps[mapname]
        return self._run(go)

    def @@gl_maps(self):
        return self._run(lambda: sorted(self._maps))

    def @@gl_extent(self, «mapname»):
        def go():
            _name(mapname)
            m = self._map(mapname)
            return Rect(0, 0, m.w, m.h)
        return self._run(go)

    def @@gl_add_layer(self, «mapname, layer, fill»):
        def go():
            _name(mapname)
            _name(layer)
            _value(fill)
            m = self._map(mapname)
            if layer in m.layers:
                raise Conflict(f"layer {layer} exists")
            if len(m.layers) >= _LAYERS_MAX:
                raise Full("too many layers")
            m.layers[layer] = [fill] * (m.w * m.h)
        return self._run(go)

    def @@gl_drop_layer(self, «mapname, layer»):
        def go():
            _name(mapname)
            _name(layer)
            m, _ = self._open(mapname, layer)
            del m.layers[layer]
        return self._run(go)

    def @@gl_layers(self, «mapname»):
        def go():
            _name(mapname)
            return sorted(self._map(mapname).layers)
        return self._run(go)

    def @@gl_has_layer(self, «mapname, layer»):
        def go():
            _name(mapname)
            _name(layer)
            return layer in self._map(mapname).layers
        return self._run(go)

    def @@gl_rename_layer(self, «mapname, layer, newname»):
        def go():
            _name(mapname)
            _name(layer)
            _name(newname)
            m, cells = self._open(mapname, layer)
            if newname in m.layers:
                raise Conflict(f"layer {newname} exists")
            del m.layers[layer]
            m.layers[newname] = cells
        return self._run(go)

    def @@gl_clone_layer(self, «mapname, layer, newname»):
        def go():
            _name(mapname)
            _name(layer)
            _name(newname)
            m, cells = self._open(mapname, layer)
            if newname in m.layers:
                raise Conflict(f"layer {newname} exists")
            if len(m.layers) >= _LAYERS_MAX:
                raise Full("too many layers")
            m.layers[newname] = cells[:]
        return self._run(go)

    def @@gl_get(self, «mapname, layer, at»):
        def go():
            _name(mapname)
            _name(layer)
            p = _point(at)
            m, cells = self._open(mapname, layer)
            self._inside(m, p)
            return cells[p.y * m.w + p.x]
        return self._run(go)

    def @@gl_read_row(self, «mapname, layer, y»):
        def go():
            _name(mapname)
            _name(layer)
            if not _int(y):
                raise Invalid(f"bad row {y!r}")
            m, cells = self._open(mapname, layer)
            if not 0 <= y < m.h:
                raise OutOfBounds(f"row {y} outside the map")
            return cells[y * m.w:(y + 1) * m.w]
        return self._run(go)

    def _rect_call(self, mapname, layer, rect):
        _name(mapname)
        _name(layer)
        r = _rect(rect)
        m, cells = self._open(mapname, layer)
        self._inside_rect(m, r)
        return m, cells, r

    def @@gl_read_rect(self, «mapname, layer, rect»):
        def go():
            m, cells, r = self._rect_call(mapname, layer, rect)
            return [cells[i] for i in _rect_idx(m, r)]
        return self._run(go)

    def _line_call(self, mapname, layer, line):
        _name(mapname)
        _name(layer)
        pts = _line(line)
        m, cells = self._open(mapname, layer)
        for p in pts:
            self._inside(m, p)
        return m, cells, _cells_of(pts)

    def @@gl_read_line(self, «mapname, layer, line»):
        def go():
            m, cells, trace = self._line_call(mapname, layer, line)
            return [cells[p.y * m.w + p.x] for p in trace]
        return self._run(go)

    def @@gl_sum(self, «mapname, layer, rect»):
        def go():
            m, cells, r = self._rect_call(mapname, layer, rect)
            return sum(cells[i] for i in _rect_idx(m, r))
        return self._run(go)

    def @@gl_extrema(self, «mapname, layer, rect»):
        def go():
            m, cells, r = self._rect_call(mapname, layer, rect)
            vals = [cells[i] for i in _rect_idx(m, r)]
            return (min(vals), max(vals))
        return self._run(go)

    def @@gl_count(self, «mapname, layer, rect, value»):
        def go():
            _value(value)
            m, cells, r = self._rect_call(mapname, layer, rect)
            return sum(1 for i in _rect_idx(m, r) if cells[i] == value)
        return self._run(go)

    def @@gl_find(self, «mapname, layer, value, start»):
        def go():
            _name(mapname)
            _name(layer)
            _value(value)
            p = _point(start)
            m, cells = self._open(mapname, layer)
            self._inside(m, p)
            for i in range(p.y * m.w + p.x, m.w * m.h):
                if cells[i] == value:
                    return Point(i % m.w, i // m.w)
            raise NotFound(f"no cell holds {value}")
        return self._run(go)

    def _seed_call(self, mapname, layer, seed):
        _name(mapname)
        _name(layer)
        p = _point(seed)
        m, cells = self._open(mapname, layer)
        self._inside(m, p)
        return m, cells, p

    def @@gl_region_size(self, «mapname, layer, seed»):
        def go():
            m, cells, p = self._seed_call(mapname, layer, seed)
            return len(_region(m, cells, p))
        return self._run(go)

    def @@gl_region_bounds(self, «mapname, layer, seed»):
        def go():
            m, cells, p = self._seed_call(mapname, layer, seed)
            return _cover(_region(m, cells, p), m)
        return self._run(go)

    def @@gl_bounds(self, «mapname, layer, value»):
        def go():
            _name(mapname)
            _name(layer)
            _value(value)
            m, cells = self._open(mapname, layer)
            idx = [i for i, v in enumerate(cells) if v == value]
            if not idx:
                raise NotFound(f"no cell holds {value}")
            return _cover(idx, m)
        return self._run(go)

    def @@gl_trace(self, «origin, target»):
        def go():
            a, b = _point(origin), _point(target)
            _coord(a)
            _coord(b)
            if max(abs(b.x - a.x), abs(b.y - a.y)) + 1 > _LINE_MAX:
                raise Invalid("line has too many cells")
            return _segment(a, b)
        return self._run(go)

    def @@gl_distance(self, «a, b, metric»):
        def go():
            p, q = _point(a), _point(b)
            _coord(p)
            _coord(q)
            dx, dy = abs(q.x - p.x), abs(q.y - p.y)
            if metric == "manhattan":
                return dx + dy
            if metric == "chebyshev":
                return max(dx, dy)
            if metric == "euclid2":
                return dx * dx + dy * dy
            raise Invalid(f"bad metric {metric!r}")
        return self._run(go)

    def @@gl_first_hit(self, «mapname, layer, origin, target, opaque»):
        def go():
            _name(mapname)
            _name(layer)
            a, b = _point(origin), _point(target)
            _value(opaque)
            m, cells = self._open(mapname, layer)
            self._inside(m, a)
            self._inside(m, b)
            for p in _segment(a, b)[1:]:
                if cells[p.y * m.w + p.x] >= opaque:
                    return p
            raise NotFound("nothing in the way")
        return self._run(go)

    def @@gl_path_cost(self, «mapname, layer, line»):
        def go():
            m, cells, trace = self._line_call(mapname, layer, line)
            return sum(cells[p.y * m.w + p.x] for p in trace[1:])
        return self._run(go)

    def _path_call(self, mapname, layer, origin, target, wall):
        _name(mapname)
        _name(layer)
        a, b = _point(origin), _point(target)
        _value(wall)
        m, cells = self._open(mapname, layer)
        self._inside(m, a)
        self._inside(m, b)
        prev = _bfs(m, cells, a, b, wall)
        if prev is None:
            raise Unreachable(f"no path from {tuple(a)} to {tuple(b)}")
        path, i = [], b.y * m.w + b.x
        while i != -1:
            path.append(Point(i % m.w, i // m.w))
            i = prev[i]
        return path[::-1]

    def @@gl_steps(self, «mapname, layer, origin, target, wall»):
        return self._run(lambda: len(self._path_call(mapname, layer, origin, target, wall)) - 1)

    def @@gl_route(self, «mapname, layer, origin, target, wall»):
        return self._run(lambda: self._path_call(mapname, layer, origin, target, wall))

    def @@gl_set(self, «mapname, layer, at, value»):
        def go():
            _name(mapname)
            _name(layer)
            p = _point(at)
            _value(value)
            m, cells = self._open(mapname, layer)
            self._inside(m, p)
            i = p.y * m.w + p.x
            old = cells[i]
            self._write(mapname, layer, m, cells, [i], [value])
            return old
        return self._run(go)

    def @@gl_fill_rect(self, «mapname, layer, rect, value»):
        def go():
            _value(value)
            m, cells, r = self._rect_call(mapname, layer, rect)
            idx = _rect_idx(m, r)
            return self._write(mapname, layer, m, cells, idx, [value] * len(idx))
        return self._run(go)

    def @@gl_fill_line(self, «mapname, layer, line, value»):
        def go():
            _value(value)
            m, cells, trace = self._line_call(mapname, layer, line)
            idx = [p.y * m.w + p.x for p in trace]
            return self._write(mapname, layer, m, cells, idx, [value] * len(idx))
        return self._run(go)

    def @@gl_flood(self, «mapname, layer, seed, value»):
        def go():
            _value(value)
            m, cells, p = self._seed_call(mapname, layer, seed)
            idx = _region(m, cells, p)
            return self._write(mapname, layer, m, cells, idx, [value] * len(idx))
        return self._run(go)

    def @@gl_replace(self, «mapname, layer, rect, was, now»):
        def go():
            _value(was)
            _value(now)
            m, cells, r = self._rect_call(mapname, layer, rect)
            idx = [i for i in _rect_idx(m, r) if cells[i] == was]
            return self._write(mapname, layer, m, cells, idx, [now] * len(idx))
        return self._run(go)

    def @@gl_shift(self, «mapname, layer, rect, delta»):
        def go():
            _value(delta)
            m, cells, r = self._rect_call(mapname, layer, rect)
            idx = _rect_idx(m, r)
            vals = [cells[i] + delta for i in idx]
            if any(not -_VMAX <= v <= _VMAX for v in vals):
                raise Invalid("a shifted value is out of range")
            return self._write(mapname, layer, m, cells, idx, vals)
        return self._run(go)

    def @@gl_write_rect(self, «mapname, layer, rect, values»):
        def go():
            m, cells, r = self._rect_call(mapname, layer, rect)
            if not isinstance(values, (list, tuple)) or len(values) != r.w * r.h:
                raise Invalid("wrong number of values")
            for v in values:
                _value(v)
            return self._write(mapname, layer, m, cells, _rect_idx(m, r), list(values))
        return self._run(go)

    def _copy(self, mapname, src, rect, dst, at, clear):
        _name(mapname)
        _name(src)
        _name(dst)
        r = _rect(rect)
        p = _point(at)
        if clear is not None:
            _value(clear)
        m = self._map(mapname)
        scells = self._layer(m, mapname, src)
        dcells = self._layer(m, mapname, dst)
        self._inside_rect(m, r)
        self._inside_rect(m, Rect(p.x, p.y, r.w, r.h))
        idx, vals = [], []
        for dy in range(r.h):
            for dx in range(r.w):
                v = scells[(r.y + dy) * m.w + r.x + dx]
                if v != clear:
                    idx.append((p.y + dy) * m.w + p.x + dx)
                    vals.append(v)
        return self._write(mapname, dst, m, dcells, idx, vals)

    def @@gl_copy_rect(self, «mapname, src, rect, dst, at»):
        return self._run(lambda: self._copy(mapname, src, rect, dst, at, None))

    def @@gl_stamp(self, «mapname, src, rect, dst, at, clear»):
        def go():
            _value(clear)
            return self._copy(mapname, src, rect, dst, at, clear)
        return self._run(go)

    def @@gl_lock(self, «mapname, rect»):
        def go():
            _name(mapname)
            r = _rect(rect)
            m = self._map(mapname)
            self._inside_rect(m, r)
            if len(m.locks) >= _LOCKS_MAX:
                raise Full("too many locks")
            n = max(m.locks, default=0) + 1
            m.locks[n] = r
            return n
        return self._run(go)

    def @@gl_unlock(self, «mapname, id»):
        def go():
            _name(mapname)
            if not _int(id):
                raise Invalid(f"bad lock {id!r}")
            m = self._map(mapname)
            if id not in m.locks:
                raise NotFound(f"no lock {id}")
            del m.locks[id]
        return self._run(go)

    def @@gl_locks(self, «mapname»):
        def go():
            _name(mapname)
            m = self._map(mapname)
            return [(i, m.locks[i]) for i in sorted(m.locks)]
        return self._run(go)

    def @@gl_is_locked(self, «mapname, at»):
        def go():
            _name(mapname)
            p = _point(at)
            m = self._map(mapname)
            self._inside(m, p)
            return any(r.x <= p.x < r.x + r.w and r.y <= p.y < r.y + r.h for r in m.locks.values())
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
