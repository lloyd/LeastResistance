//! gridline: named maps of integer layers. See gridline.md.
#![allow(dead_code)]

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet, VecDeque};
use std::fmt;
use std::fmt::Write as _;

const FIXTURE: &str = "gridline_fixture.txt";
const STATE: &str = "gridline_state.txt";
const VMAX: i64 = 999_999_999;
const CMAX: i64 = 1_000_000;
const DIM_MAX: i64 = 64;
const MAPS_MAX: usize = 16;
const LAYERS_MAX: usize = 16;
const LOCKS_MAX: usize = 64;
const LINE_MAX: usize = 4096;

/// A cell: `x` is its column, `y` its row.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub struct Point {
    pub x: i64,
    pub y: i64,
}

/// The cells from column `x` to `x + w - 1` and row `y` to `y + h - 1`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Default)]
pub struct Rect {
    pub x: i64,
    pub y: i64,
    pub w: i64,
    pub h: i64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Error {
    Invalid(String),
    NotFound(String),
    Conflict(String),
    OutOfBounds(String),
    Busy(String),
    Locked(String),
    Unreachable(String),
    Full(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Invalid(m) => write!(f, "invalid: {m}"),
            Error::NotFound(m) => write!(f, "not_found: {m}"),
            Error::Conflict(m) => write!(f, "conflict: {m}"),
            Error::OutOfBounds(m) => write!(f, "out_of_bounds: {m}"),
            Error::Busy(m) => write!(f, "busy: {m}"),
            Error::Locked(m) => write!(f, "locked: {m}"),
            Error::Unreachable(m) => write!(f, "unreachable: {m}"),
            Error::Full(m) => write!(f, "full: {m}"),
        }
    }
}

impl std::error::Error for Error {}

struct Grid {
    w: i64,
    h: i64,
    layers: BTreeMap<String, Vec<i64>>,
    locks: BTreeMap<i64, Rect>,
}

impl Grid {
    fn new(w: i64, h: i64) -> Self {
        Grid { w, h, layers: BTreeMap::new(), locks: BTreeMap::new() }
    }

    fn index(&self, p: Point) -> usize {
        (p.y * self.w + p.x) as usize
    }

    fn point(&self, i: usize) -> Point {
        Point { x: i as i64 % self.w, y: i as i64 / self.w }
    }

    fn layer(&self, layer: &str) -> Result<&Vec<i64>, Error> {
        self.layers.get(layer).ok_or_else(|| Error::NotFound(format!("no layer {layer}")))
    }

    fn inside(&self, p: Point) -> Result<(), Error> {
        if p.x < 0 || p.x >= self.w || p.y < 0 || p.y >= self.h {
            return Err(Error::OutOfBounds(format!("point {p:?} outside the map")));
        }
        Ok(())
    }

    fn inside_rect(&self, r: Rect) -> Result<(), Error> {
        if r.x < 0 || r.y < 0 || r.w > self.w || r.h > self.h || r.x > self.w - r.w || r.y > self.h - r.h {
            return Err(Error::OutOfBounds(format!("rect {r:?} outside the map")));
        }
        Ok(())
    }

    fn rect_idx(&self, r: Rect) -> Vec<usize> {
        let mut out = Vec::new();
        for y in r.y..r.y + r.h {
            for x in r.x..r.x + r.w {
                out.push((y * self.w + x) as usize);
            }
        }
        out
    }

    fn region(&self, cells: &[i64], seed: Point) -> Vec<usize> {
        let start = self.index(seed);
        let want = cells[start];
        let mut seen = HashSet::from([start]);
        let mut todo = vec![start];
        let mut out = vec![start];
        while let Some(i) = todo.pop() {
            let p = self.point(i);
            for (dx, dy) in NEIGHBOURS {
                let q = Point { x: p.x + dx, y: p.y + dy };
                if self.inside(q).is_ok() {
                    let j = self.index(q);
                    if cells[j] == want && seen.insert(j) {
                        todo.push(j);
                        out.push(j);
                    }
                }
            }
        }
        out
    }

    fn cover(&self, idx: &[usize]) -> Rect {
        let (mut x0, mut y0, mut x1, mut y1) = (self.w, self.h, -1, -1);
        for &i in idx {
            let p = self.point(i);
            x0 = x0.min(p.x);
            y0 = y0.min(p.y);
            x1 = x1.max(p.x);
            y1 = y1.max(p.y);
        }
        Rect { x: x0, y: y0, w: x1 - x0 + 1, h: y1 - y0 + 1 }
    }

    /// Predecessors from a breadth-first search out of a, or None when b cannot be reached.
    fn bfs(&self, cells: &[i64], a: Point, b: Point, wall: i64) -> Option<HashMap<usize, usize>> {
        let (ia, ib) = (self.index(a), self.index(b));
        if cells[ia] >= wall || cells[ib] >= wall {
            return None;
        }
        let mut prev = HashMap::from([(ia, usize::MAX)]);
        let mut queue = VecDeque::from([ia]);
        while let Some(i) = queue.pop_front() {
            if i == ib {
                return Some(prev);
            }
            let p = self.point(i);
            for (dx, dy) in NEIGHBOURS {
                let q = Point { x: p.x + dx, y: p.y + dy };
                if self.inside(q).is_ok() {
                    let j = self.index(q);
                    if !prev.contains_key(&j) && cells[j] < wall {
                        prev.insert(j, i);
                        queue.push_back(j);
                    }
                }
            }
        }
        None
    }
}

const NEIGHBOURS: [(i64, i64); 4] = [(0, -1), (1, 0), (0, 1), (-1, 0)];

pub struct Client {
    maps: BTreeMap<String, Grid>,
    busy: BTreeSet<String>,
    attempts: HashMap<String, i64>,
    save: Option<&'static str>,
    calls: u64,
}

fn check_name(s: &str) -> Result<(), Error> {
    let ok = (1..=16).contains(&s.len())
        && s.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_');
    if ok { Ok(()) } else { Err(Error::Invalid(format!("bad name {s:?}"))) }
}

fn check_value(v: i64) -> Result<(), Error> {
    if (-VMAX..=VMAX).contains(&v) { Ok(()) } else { Err(Error::Invalid(format!("bad value {v}"))) }
}

fn check_rect(r: Rect) -> Result<(), Error> {
    if r.w < 1 || r.h < 1 {
        return Err(Error::Invalid(format!("bad rect {r:?}")));
    }
    Ok(())
}

fn check_line(pts: &[Point]) -> Result<(), Error> {
    if pts.is_empty() || pts.len() > LINE_MAX {
        return Err(Error::Invalid(format!("bad polyline of {} points", pts.len())));
    }
    Ok(())
}

fn check_coord(p: Point) -> Result<(), Error> {
    if p.x.abs() > CMAX || p.y.abs() > CMAX {
        return Err(Error::Invalid(format!("coordinate out of range {p:?}")));
    }
    Ok(())
}

fn segment(a: Point, b: Point) -> Vec<Point> {
    let (mut x0, mut y0) = (a.x, a.y);
    let (dx, dy) = ((b.x - x0).abs(), -(b.y - y0).abs());
    let sx = if x0 < b.x { 1 } else { -1 };
    let sy = if y0 < b.y { 1 } else { -1 };
    let mut err = dx + dy;
    let mut out = Vec::new();
    loop {
        out.push(Point { x: x0, y: y0 });
        if x0 == b.x && y0 == b.y {
            return out;
        }
        let e2 = 2 * err;
        if e2 >= dy {
            err += dy;
            x0 += sx;
        }
        if e2 <= dx {
            err += dx;
            y0 += sy;
        }
    }
}

/// The polyline's cells; the length is known from the points, so an
/// overlong polyline is refused before anything is traced.
fn cells_of(pts: &[Point]) -> Result<Vec<Point>, Error> {
    let n: i64 = 1 + pts.windows(2).map(|s| (s[1].x - s[0].x).abs().max((s[1].y - s[0].y).abs())).sum::<i64>();
    if n > LINE_MAX as i64 {
        return Err(Error::Invalid(format!("polyline has {n} cells")));
    }
    let mut out = vec![pts[0]];
    for s in pts.windows(2) {
        out.extend(segment(s[0], s[1]).into_iter().skip(1));
    }
    Ok(out)
}

fn parse(text: &str) -> (BTreeMap<String, Grid>, BTreeSet<String>) {
    let mut maps: BTreeMap<String, Grid> = BTreeMap::new();
    let mut busy = BTreeSet::new();
    let (mut cur, mut layer) = (String::new(), String::new());
    for line in text.lines() {
        let f: Vec<&str> = line.split_whitespace().collect();
        let n: Vec<i64> = f.iter().map(|s| s.parse().unwrap_or(0)).collect();
        match f.first() {
            Some(&"map") => {
                cur = f[1].to_string();
                maps.insert(cur.clone(), Grid::new(n[2], n[3]));
            }
            Some(&"lock") => {
                if let Some(g) = maps.get_mut(&cur) {
                    g.locks.insert(n[1], Rect { x: n[2], y: n[3], w: n[4], h: n[5] });
                }
            }
            Some(&"layer") => {
                layer = f[1].to_string();
                if let Some(g) = maps.get_mut(&cur) {
                    g.layers.insert(layer.clone(), Vec::new());
                }
            }
            Some(&"row") => {
                if let Some(cells) = maps.get_mut(&cur).and_then(|g| g.layers.get_mut(&layer)) {
                    cells.extend_from_slice(&n[1..]);
                }
            }
            Some(&"busy") => {
                busy.insert(format!("{} {} {}", f[1], f[2], f[3]));
            }
            _ => {}
        }
    }
    (maps, busy)
}

impl Client {
    fn dump(&self) -> String {
        let mut out = String::new();
        for (name, g) in &self.maps {
            let _ = writeln!(out, "map {name} {} {}", g.w, g.h);
            for (id, r) in &g.locks {
                let _ = writeln!(out, "lock {id} {} {} {} {}", r.x, r.y, r.w, r.h);
            }
            for (lname, cells) in &g.layers {
                let _ = writeln!(out, "layer {lname}");
                for row in cells.chunks(g.w as usize) {
                    out.push_str("row");
                    for v in row {
                        let _ = write!(out, " {v}");
                    }
                    out.push('\n');
                }
            }
        }
        out
    }

    fn run<T>(&mut self, f: impl FnOnce(&mut Self) -> Result<T, Error>) -> Result<T, Error> {
        self.calls += 1;
        let r = f(self);
        if let Some(path) = self.save {
            let _ = std::fs::write(path, format!("{}calls {}\n", self.dump(), self.calls));
        }
        r
    }

    fn grid_of(&self, mapname: &str) -> Result<&Grid, Error> {
        self.maps.get(mapname).ok_or_else(|| Error::NotFound(format!("no map {mapname}")))
    }

    fn grid_mut(&mut self, mapname: &str) -> Result<&mut Grid, Error> {
        self.maps.get_mut(mapname).ok_or_else(|| Error::NotFound(format!("no map {mapname}")))
    }

    fn open_layer(&self, mapname: &str, layer: &str) -> Result<(&Grid, &Vec<i64>), Error> {
        let g = self.grid_of(mapname)?;
        Ok((g, g.layer(layer)?))
    }

    fn rect_call(&self, mapname: &str, layer: &str, rect: Rect) -> Result<(&Grid, &Vec<i64>), Error> {
        check_name(mapname)?;
        check_name(layer)?;
        check_rect(rect)?;
        let (g, cells) = self.open_layer(mapname, layer)?;
        g.inside_rect(rect)?;
        Ok((g, cells))
    }

    fn seed_call(&self, mapname: &str, layer: &str, seed: Point) -> Result<(&Grid, &Vec<i64>), Error> {
        check_name(mapname)?;
        check_name(layer)?;
        let (g, cells) = self.open_layer(mapname, layer)?;
        g.inside(seed)?;
        Ok((g, cells))
    }

    /// The map's width and the polyline's cells as row-major offsets.
    fn line_call(&self, mapname: &str, layer: &str, line: &[Point]) -> Result<(Vec<usize>, &Vec<i64>), Error> {
        check_name(mapname)?;
        check_name(layer)?;
        check_line(line)?;
        let (g, cells) = self.open_layer(mapname, layer)?;
        for &p in line {
            g.inside(p)?;
        }
        Ok((cells_of(line)?.into_iter().map(|p| g.index(p)).collect(), cells))
    }

    fn path_call(&self, mapname: &str, layer: &str, origin: Point, target: Point, wall: i64) -> Result<Vec<Point>, Error> {
        check_name(mapname)?;
        check_name(layer)?;
        check_value(wall)?;
        let (g, cells) = self.open_layer(mapname, layer)?;
        g.inside(origin)?;
        g.inside(target)?;
        let prev = g
            .bfs(cells, origin, target, wall)
            .ok_or_else(|| Error::Unreachable(format!("no path from {origin:?} to {target:?}")))?;
        let mut path = Vec::new();
        let mut i = g.index(target);
        while i != usize::MAX {
            path.push(g.point(i));
            i = prev[&i];
        }
        path.reverse();
        Ok(path)
    }

    /// The shared tail of every write: the attempt, busy, locks, then the cells.
    fn commit(&mut self, mapname: &str, layer: &str, idx: &[usize], vals: &[i64]) -> Result<i64, Error> {
        let key = format!("{mapname} {layer}");
        let n = self.attempts.entry(key.clone()).or_insert(0);
        *n += 1;
        if self.busy.contains(&format!("{key} {n}")) {
            return Err(Error::Busy(format!("layer {layer} is busy")));
        }
        let g = self.grid_mut(mapname)?;
        for &i in idx {
            let p = g.point(i);
            if g.locks.values().any(|r| p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h) {
                return Err(Error::Locked(format!("cell {} {} is locked", p.x, p.y)));
            }
        }
        let cells = g.layers.get_mut(layer).ok_or_else(|| Error::NotFound(format!("no layer {layer}")))?;
        let mut changed = HashSet::new();
        for (&i, &v) in idx.iter().zip(vals) {
            if cells[i] != v {
                changed.insert(i);
            }
            cells[i] = v;
        }
        Ok(changed.len() as i64)
    }

    fn copy_cells(&mut self, mapname: &str, src: &str, rect: Rect, dst: &str, at: Point, clear: Option<i64>) -> Result<i64, Error> {
        check_name(mapname)?;
        check_name(src)?;
        check_name(dst)?;
        check_rect(rect)?;
        if let Some(v) = clear {
            check_value(v)?;
        }
        let g = self.grid_of(mapname)?;
        let scells = g.layer(src)?;
        g.layer(dst)?;
        g.inside_rect(rect)?;
        g.inside_rect(Rect { x: at.x, y: at.y, ..rect })?;
        let (mut idx, mut vals) = (Vec::new(), Vec::new());
        for dy in 0..rect.h {
            for dx in 0..rect.w {
                let v = scells[g.index(Point { x: rect.x + dx, y: rect.y + dy })];
                if clear != Some(v) {
                    idx.push(g.index(Point { x: at.x + dx, y: at.y + dy }));
                    vals.push(v);
                }
            }
        }
        self.commit(mapname, dst, &idx, &vals)
    }

    /// Creates a map with no layers and no locks.
    pub fn @@gl_create_map(&mut self, «mapname: &str, width: i64, height: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            if !(1..=DIM_MAX).contains(&width) || !(1..=DIM_MAX).contains(&height) {
                return Err(Error::Invalid(format!("bad size {width} by {height}")));
            }
            if c.maps.contains_key(mapname) {
                return Err(Error::Conflict(format!("map {mapname} exists")));
            }
            if c.maps.len() >= MAPS_MAX {
                return Err(Error::Full("too many maps".to_string()));
            }
            c.maps.insert(mapname.to_string(), Grid::new(width, height));
            Ok(())
        })
    }

    /// Deletes a map with its layers and locks.
    pub fn @@gl_drop_map(&mut self, «mapname: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            c.grid_of(mapname)?;
            c.maps.remove(mapname);
            Ok(())
        })
    }

    /// The names of all maps, in ascending order.
    pub fn @@gl_maps(&mut self) -> Result<Vec<String>, Error> {
        self.run(|c| Ok(c.maps.keys().cloned().collect()))
    }

    /// The rect of the whole map.
    pub fn @@gl_extent(&mut self, «mapname: &str») -> Result<Rect, Error> {
        self.run(|c| {
            check_name(mapname)?;
            let g = c.grid_of(mapname)?;
            Ok(Rect { x: 0, y: 0, w: g.w, h: g.h })
        })
    }

    /// Adds a layer with every cell set to fill.
    pub fn @@gl_add_layer(&mut self, «mapname: &str, layer: &str, fill: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            check_value(fill)?;
            let g = c.grid_mut(mapname)?;
            if g.layers.contains_key(layer) {
                return Err(Error::Conflict(format!("layer {layer} exists")));
            }
            if g.layers.len() >= LAYERS_MAX {
                return Err(Error::Full("too many layers".to_string()));
            }
            let n = (g.w * g.h) as usize;
            g.layers.insert(layer.to_string(), vec![fill; n]);
            Ok(())
        })
    }

    /// Deletes a layer.
    pub fn @@gl_drop_layer(&mut self, «mapname: &str, layer: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            let g = c.grid_mut(mapname)?;
            g.layers.remove(layer).map(|_| ()).ok_or_else(|| Error::NotFound(format!("no layer {layer}")))
        })
    }

    /// The names of the map's layers, in ascending order.
    pub fn @@gl_layers(&mut self, «mapname: &str») -> Result<Vec<String>, Error> {
        self.run(|c| {
            check_name(mapname)?;
            Ok(c.grid_of(mapname)?.layers.keys().cloned().collect())
        })
    }

    /// Whether the map has the layer.
    pub fn @@gl_has_layer(&mut self, «mapname: &str, layer: &str») -> Result<bool, Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            Ok(c.grid_of(mapname)?.layers.contains_key(layer))
        })
    }

    /// Renames a layer.
    pub fn @@gl_rename_layer(&mut self, «mapname: &str, layer: &str, newname: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            check_name(newname)?;
            let g = c.grid_mut(mapname)?;
            g.layer(layer)?;
            if g.layers.contains_key(newname) {
                return Err(Error::Conflict(format!("layer {newname} exists")));
            }
            if let Some(cells) = g.layers.remove(layer) {
                g.layers.insert(newname.to_string(), cells);
            }
            Ok(())
        })
    }

    /// Adds a layer newname holding a copy of layer.
    pub fn @@gl_clone_layer(&mut self, «mapname: &str, layer: &str, newname: &str») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            check_name(newname)?;
            let g = c.grid_mut(mapname)?;
            let cells = g.layer(layer)?.clone();
            if g.layers.contains_key(newname) {
                return Err(Error::Conflict(format!("layer {newname} exists")));
            }
            if g.layers.len() >= LAYERS_MAX {
                return Err(Error::Full("too many layers".to_string()));
            }
            g.layers.insert(newname.to_string(), cells);
            Ok(())
        })
    }

    /// The value of one cell.
    pub fn @@gl_get(&mut self, «mapname: &str, layer: &str, at: Point») -> Result<i64, Error> {
        self.run(|c| {
            let (g, cells) = c.seed_call(mapname, layer, at)?;
            Ok(cells[g.index(at)])
        })
    }

    /// The values of row y, left to right.
    pub fn @@gl_read_row(&mut self, «mapname: &str, layer: &str, y: i64») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            let (g, cells) = c.open_layer(mapname, layer)?;
            if y < 0 || y >= g.h {
                return Err(Error::OutOfBounds(format!("row {y} outside the map")));
            }
            Ok(cells[(y * g.w) as usize..((y + 1) * g.w) as usize].to_vec())
        })
    }

    /// The values of a rect's cells, row by row from the top.
    pub fn @@gl_read_rect(&mut self, «mapname: &str, layer: &str, rect: Rect») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            Ok(g.rect_idx(rect).into_iter().map(|i| cells[i]).collect())
        })
    }

    /// The values of a polyline's cells, in order, repeats included.
    pub fn @@gl_read_line(&mut self, «mapname: &str, layer: &str, line: &[Point]») -> Result<Vec<i64>, Error> {
        self.run(|c| {
            let (idx, cells) = c.line_call(mapname, layer, line)?;
            Ok(idx.into_iter().map(|i| cells[i]).collect())
        })
    }

    /// The sum of a rect's values.
    pub fn @@gl_sum(&mut self, «mapname: &str, layer: &str, rect: Rect») -> Result<i64, Error> {
        self.run(|c| {
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            Ok(g.rect_idx(rect).into_iter().map(|i| cells[i]).sum())
        })
    }

    /// The smallest and the largest of a rect's values.
    pub fn @@gl_extrema(&mut self, «mapname: &str, layer: &str, rect: Rect») -> Result<(i64, i64), Error> {
        self.run(|c| {
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            let vals: Vec<i64> = g.rect_idx(rect).into_iter().map(|i| cells[i]).collect();
            Ok((vals.iter().copied().min().unwrap_or(0), vals.iter().copied().max().unwrap_or(0)))
        })
    }

    /// How many of a rect's cells hold value.
    pub fn @@gl_count(&mut self, «mapname: &str, layer: &str, rect: Rect, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(value)?;
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            Ok(g.rect_idx(rect).into_iter().filter(|&i| cells[i] == value).count() as i64)
        })
    }

    /// The first cell holding value at or after start, row by row.
    pub fn @@gl_find(&mut self, «mapname: &str, layer: &str, value: i64, start: Point») -> Result<Point, Error> {
        self.run(|c| {
            check_value(value)?;
            let (g, cells) = c.seed_call(mapname, layer, start)?;
            (g.index(start)..cells.len())
                .find(|&i| cells[i] == value)
                .map(|i| g.point(i))
                .ok_or_else(|| Error::NotFound(format!("no cell holds {value}")))
        })
    }

    /// The number of cells in the seed's region.
    pub fn @@gl_region_size(&mut self, «mapname: &str, layer: &str, seed: Point») -> Result<i64, Error> {
        self.run(|c| {
            let (g, cells) = c.seed_call(mapname, layer, seed)?;
            Ok(g.region(cells, seed).len() as i64)
        })
    }

    /// The smallest rect holding the seed's region.
    pub fn @@gl_region_bounds(&mut self, «mapname: &str, layer: &str, seed: Point») -> Result<Rect, Error> {
        self.run(|c| {
            let (g, cells) = c.seed_call(mapname, layer, seed)?;
            Ok(g.cover(&g.region(cells, seed)))
        })
    }

    /// The smallest rect holding every cell whose value is value.
    pub fn @@gl_bounds(&mut self, «mapname: &str, layer: &str, value: i64») -> Result<Rect, Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            check_value(value)?;
            let (g, cells) = c.open_layer(mapname, layer)?;
            let idx: Vec<usize> = (0..cells.len()).filter(|&i| cells[i] == value).collect();
            if idx.is_empty() {
                return Err(Error::NotFound(format!("no cell holds {value}")));
            }
            Ok(g.cover(&idx))
        })
    }

    /// The cells of the line from origin to target.
    pub fn @@gl_trace(&mut self, «origin: Point, target: Point») -> Result<Vec<Point>, Error> {
        self.run(|_| {
            check_coord(origin)?;
            check_coord(target)?;
            if (target.x - origin.x).abs().max((target.y - origin.y).abs()) + 1 > LINE_MAX as i64 {
                return Err(Error::Invalid("line has too many cells".to_string()));
            }
            Ok(segment(origin, target))
        })
    }

    /// The distance between two points: "manhattan", "chebyshev" or "euclid2".
    pub fn @@gl_distance(&mut self, «a: Point, b: Point, metric: &str») -> Result<i64, Error> {
        self.run(|_| {
            check_coord(a)?;
            check_coord(b)?;
            let (dx, dy) = ((b.x - a.x).abs(), (b.y - a.y).abs());
            match metric {
                "manhattan" => Ok(dx + dy),
                "chebyshev" => Ok(dx.max(dy)),
                "euclid2" => Ok(dx * dx + dy * dy),
                _ => Err(Error::Invalid(format!("bad metric {metric:?}"))),
            }
        })
    }

    /// The first cell after origin, up to target, whose value is at least opaque.
    pub fn @@gl_first_hit(&mut self, «mapname: &str, layer: &str, origin: Point, target: Point, opaque: i64») -> Result<Point, Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_name(layer)?;
            check_value(opaque)?;
            let (g, cells) = c.open_layer(mapname, layer)?;
            g.inside(origin)?;
            g.inside(target)?;
            segment(origin, target)
                .into_iter()
                .skip(1)
                .find(|&p| cells[g.index(p)] >= opaque)
                .ok_or_else(|| Error::NotFound("nothing in the way".to_string()))
        })
    }

    /// The sum of a polyline's values without its first cell.
    pub fn @@gl_path_cost(&mut self, «mapname: &str, layer: &str, line: &[Point]») -> Result<i64, Error> {
        self.run(|c| {
            let (idx, cells) = c.line_call(mapname, layer, line)?;
            Ok(idx.into_iter().skip(1).map(|i| cells[i]).sum())
        })
    }

    /// The fewest steps of a path from origin to target.
    pub fn @@gl_steps(&mut self, «mapname: &str, layer: &str, origin: Point, target: Point, wall: i64») -> Result<i64, Error> {
        self.run(|c| Ok(c.path_call(mapname, layer, origin, target, wall)?.len() as i64 - 1))
    }

    /// A pinned path with the fewest steps: every cell from origin to target.
    pub fn @@gl_route(&mut self, «mapname: &str, layer: &str, origin: Point, target: Point, wall: i64») -> Result<Vec<Point>, Error> {
        self.run(|c| c.path_call(mapname, layer, origin, target, wall))
    }

    /// Writes one cell; returns the value it held before.
    pub fn @@gl_set(&mut self, «mapname: &str, layer: &str, at: Point, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(value)?;
            let (g, cells) = c.seed_call(mapname, layer, at)?;
            let i = g.index(at);
            let old = cells[i];
            c.commit(mapname, layer, &[i], &[value])?;
            Ok(old)
        })
    }

    /// Sets every cell of the rect to value; returns how many changed.
    pub fn @@gl_fill_rect(&mut self, «mapname: &str, layer: &str, rect: Rect, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(value)?;
            let (g, _) = c.rect_call(mapname, layer, rect)?;
            let idx = g.rect_idx(rect);
            c.commit(mapname, layer, &idx, &vec![value; idx.len()])
        })
    }

    /// Sets every cell of a polyline to value; returns how many changed.
    pub fn @@gl_fill_line(&mut self, «mapname: &str, layer: &str, line: &[Point], value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(value)?;
            let (idx, _) = c.line_call(mapname, layer, line)?;
            c.commit(mapname, layer, &idx, &vec![value; idx.len()])
        })
    }

    /// Sets every cell of the seed's region to value; returns how many changed.
    pub fn @@gl_flood(&mut self, «mapname: &str, layer: &str, seed: Point, value: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(value)?;
            let (g, cells) = c.seed_call(mapname, layer, seed)?;
            let idx = g.region(cells, seed);
            c.commit(mapname, layer, &idx, &vec![value; idx.len()])
        })
    }

    /// Sets the cells of the rect that hold was to now; returns how many changed.
    pub fn @@gl_replace(&mut self, «mapname: &str, layer: &str, rect: Rect, was: i64, now: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(was)?;
            check_value(now)?;
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            let idx: Vec<usize> = g.rect_idx(rect).into_iter().filter(|&i| cells[i] == was).collect();
            c.commit(mapname, layer, &idx, &vec![now; idx.len()])
        })
    }

    /// Adds delta to every cell of the rect; returns how many changed.
    pub fn @@gl_shift(&mut self, «mapname: &str, layer: &str, rect: Rect, delta: i64») -> Result<i64, Error> {
        self.run(|c| {
            check_value(delta)?;
            let (g, cells) = c.rect_call(mapname, layer, rect)?;
            let idx = g.rect_idx(rect);
            let vals: Vec<i64> = idx.iter().map(|&i| cells[i] + delta).collect();
            if vals.iter().any(|v| !(-VMAX..=VMAX).contains(v)) {
                return Err(Error::Invalid("a shifted value is out of range".to_string()));
            }
            c.commit(mapname, layer, &idx, &vals)
        })
    }

    /// Sets the rect's cells to values, row by row; returns how many changed.
    pub fn @@gl_write_rect(&mut self, «mapname: &str, layer: &str, rect: Rect, values: &[i64]») -> Result<i64, Error> {
        self.run(|c| {
            let (g, _) = c.rect_call(mapname, layer, rect)?;
            if values.len() as i64 != rect.w * rect.h {
                return Err(Error::Invalid(format!("{} values for {} cells", values.len(), rect.w * rect.h)));
            }
            for &v in values {
                check_value(v)?;
            }
            let idx = g.rect_idx(rect);
            c.commit(mapname, layer, &idx, values)
        })
    }

    /// Copies a rect of layer src to the same-sized rect at `at` on layer dst; returns how many changed.
    pub fn @@gl_copy_rect(&mut self, «mapname: &str, src: &str, rect: Rect, dst: &str, at: Point») -> Result<i64, Error> {
        self.run(|c| c.copy_cells(mapname, src, rect, dst, at, None))
    }

    /// As copying, but only the cells whose source value is not clear.
    pub fn @@gl_stamp(&mut self, «mapname: &str, src: &str, rect: Rect, dst: &str, at: Point, clear: i64») -> Result<i64, Error> {
        self.run(|c| c.copy_cells(mapname, src, rect, dst, at, Some(clear)))
    }

    /// Locks a rect; returns its number.
    pub fn @@gl_lock(&mut self, «mapname: &str, rect: Rect») -> Result<i64, Error> {
        self.run(|c| {
            check_name(mapname)?;
            check_rect(rect)?;
            let g = c.grid_mut(mapname)?;
            g.inside_rect(rect)?;
            if g.locks.len() >= LOCKS_MAX {
                return Err(Error::Full("too many locks".to_string()));
            }
            let n = g.locks.keys().next_back().copied().unwrap_or(0) + 1;
            g.locks.insert(n, rect);
            Ok(n)
        })
    }

    /// Removes a lock.
    pub fn @@gl_unlock(&mut self, «mapname: &str, id: i64») -> Result<(), Error> {
        self.run(|c| {
            check_name(mapname)?;
            let g = c.grid_mut(mapname)?;
            g.locks.remove(&id).map(|_| ()).ok_or_else(|| Error::NotFound(format!("no lock {id}")))
        })
    }

    /// The map's locks as number and rect, in ascending order of number.
    pub fn @@gl_locks(&mut self, «mapname: &str») -> Result<Vec<(i64, Rect)>, Error> {
        self.run(|c| {
            check_name(mapname)?;
            Ok(c.grid_of(mapname)?.locks.iter().map(|(&id, &r)| (id, r)).collect())
        })
    }

    /// Whether any lock holds the cell.
    pub fn @@gl_is_locked(&mut self, «mapname: &str, at: Point») -> Result<bool, Error> {
        self.run(|c| {
            check_name(mapname)?;
            let g = c.grid_of(mapname)?;
            g.inside(at)?;
            Ok(g.locks.values().any(|r| at.x >= r.x && at.x < r.x + r.w && at.y >= r.y && at.y < r.y + r.h))
        })
    }
}

/// Loads the store. Not counted as a call.
pub fn connect() -> Client {
    let text = std::fs::read_to_string(FIXTURE).unwrap_or_default();
    let (maps, busy) = parse(&text);
    Client { maps, busy, attempts: HashMap::new(), save: Some(STATE), calls: 0 }
}
