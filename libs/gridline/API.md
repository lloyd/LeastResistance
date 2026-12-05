# gridline

gridline stores named maps. A map is a rectangle of `width` by `height`
cells, 1 to 64 each way, holding named layers; a layer gives every cell of
the map one integer value. A map can also hold locks: rectangles whose cells
no write may change, on any of its layers.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns.

## Types

- A **point** is a cell's `x` (column, 0 at the left) and `y` (row, 0 at the
  top).
- A **rect** is `x`, `y`, `w`, `h`: the cells from column `x` to `x + w - 1`
  and from row `y` to `y + h - 1`. `w` and `h` must be at least 1.
- A **polyline** is a list of 1 to 4096 points. Its cells are the cells of
  the line from its first point to its second, then of each later segment
  without that segment's first cell, so a joint counts once. A single point
  is just its own cell. A polyline crossing itself repeats cells.
- A **line** between two points is pinned to this variant of Bresenham's
  algorithm, which runs from the first point to the second, both included
  (so a line and its reverse can differ):

  ```
  dx = |x1 - x0|, dy = -|y1 - y0|
  sx = 1 if x0 < x1 else -1, sy = 1 if y0 < y1 else -1
  err = dx + dy
  loop:
      emit (x0, y0)
      if x0 == x1 and y0 == y1: stop
      e2 = 2 * err
      if e2 >= dy: err += dy, x0 += sx
      if e2 <= dx: err += dx, y0 += sy
  ```

  A line has max(|x1 - x0|, |y1 - y0|) + 1 cells.

Each port declares the point, rect and polyline types in its source.

## Names and values

- Map and layer names are 1 to 16 characters from `a-z`, `0-9` and `_`.
- A cell value is an integer from -999999999 to 999999999.
- A store holds at most 16 maps, a map at most 16 layers and 64 locks.

## Checks

Every call checks in this order, and the first failure is the result:

1. `invalid`: a malformed argument: a bad name or value, a rect with `w` or
   `h` below 1, a polyline that is empty or longer than 4096 points, or any
   check the function lists under its arguments.
2. `not_found`: the map does not exist, then a named layer does not (the
   order the function gives).
3. `out_of_bounds`: a point or rect argument is not wholly inside the map.
4. The function's own checks, in the order listed.
5. For a write: `busy`, then `locked` (see Writes).

## Maps and layers

### @@gl_create_map(«mapname, width, height»)

Creates a map with no layers and no locks. `width` and `height` must be 1
to 64 (`invalid`). Fails with `conflict` if the map exists, then `full` if
the store holds 16 maps.

### @@gl_drop_map(«mapname»)

Deletes a map with its layers and locks.

### @@gl_maps()

The names of all maps, in ascending order.

### @@gl_extent(«mapname»)

The rect of the whole map: `x` 0, `y` 0, `w` its width, `h` its height.

### @@gl_add_layer(«mapname, layer, fill»)

Adds a layer with every cell set to `fill`. Fails with `conflict` if the
layer exists, then `full` if the map holds 16 layers.

### @@gl_drop_layer(«mapname, layer»)

Deletes a layer. Locks do not stop it.

### @@gl_layers(«mapname»)

The names of the map's layers, in ascending order.

### @@gl_has_layer(«mapname, layer»)

Whether the map has the layer. Fails with `not_found` only for the map.

### @@gl_rename_layer(«mapname, layer, newname»)

Renames a layer. Fails with `not_found` for `layer`, then `conflict` if
`newname` exists (`layer` itself included).

### @@gl_clone_layer(«mapname, layer, newname»)

Adds a layer `newname` holding a copy of `layer`. Fails with `not_found`
for `layer`, then `conflict` if `newname` exists, then `full`.

## Reading cells

None of these is a write; locks do not stop them.

### @@gl_get(«mapname, layer, at»)

The value of one cell.

### @@gl_read_row(«mapname, layer, y»)

The values of row `y`, left to right: `width` of them. Fails with
`out_of_bounds` unless 0 <= `y` < `height`.

### @@gl_read_rect(«mapname, layer, rect»)

The values of a rect's cells, row by row from the top and left to right in
each row: `w * h` of them.

### @@gl_read_line(«mapname, layer, line»)

The values of a polyline's cells, in order, repeats included. Every point
of `line` must be inside the map (`out_of_bounds`); then it fails with
`invalid` if the polyline has more than 4096 cells.

### @@gl_sum(«mapname, layer, rect»)

The sum of a rect's values.

### @@gl_extrema(«mapname, layer, rect»)

The smallest and the largest of a rect's values, as a pair.

### @@gl_count(«mapname, layer, rect, value»)

How many of a rect's cells hold `value`.

### @@gl_find(«mapname, layer, value, start»)

The first cell holding `value` at or after `start`, taking cells row by row
from the top and left to right in each row. Fails with `not_found` if there
is none.

## Regions

A region is the set of cells reachable from a seed cell by steps up, down,
left and right (never diagonally) through cells whose value equals the
seed's.

### @@gl_region_size(«mapname, layer, seed»)

The number of cells in the seed's region.

### @@gl_region_bounds(«mapname, layer, seed»)

The smallest rect holding the seed's region.

### @@gl_bounds(«mapname, layer, value»)

The smallest rect holding every cell whose value is `value`. Fails with
`not_found` if no cell holds it.

## Geometry

### @@gl_trace(«origin, target»)

The cells of the line from `origin` to `target`, as a polyline. No map is
involved, so no point is out of bounds; it fails with `invalid` if a
coordinate is outside -1000000 to 1000000 or the line has more than 4096
cells.

### @@gl_distance(«a, b, metric»)

The distance between two points: `metric` `"manhattan"` is |dx| + |dy|,
`"chebyshev"` is max(|dx|, |dy|) and `"euclid2"` is dx * dx + dy * dy. Any
other metric, or a coordinate outside -1000000 to 1000000, fails with
`invalid`.

### @@gl_first_hit(«mapname, layer, origin, target, opaque»)

Walks the line from `origin` to `target`, skipping `origin` and including
`target`, and returns the first cell whose value is at least `opaque`.
Fails with `not_found` if there is none (always so when `origin` equals
`target`).

## Paths

A cell is open when its value is below `wall`. A path moves up, down, left
or right, one cell a step, through open cells.

### @@gl_path_cost(«mapname, layer, line»)

The sum of the values of a polyline's cells, without its first cell, repeats
counted each time. Checks as @@gl_read_line. Walls play no part.

### @@gl_steps(«mapname, layer, origin, target, wall»)

The fewest steps of a path from `origin` to `target`. Fails with
`unreachable` if either end is not open or no path joins them.

### @@gl_route(«mapname, layer, origin, target, wall»)

A path with the fewest steps, as a polyline of every cell from `origin` to
`target`. It is pinned: a breadth-first search from `origin` that tries the
neighbours of a cell in the order up (`y - 1`), right (`x + 1`), down
(`y + 1`), left (`x - 1`), where each cell comes from the cell that first
reached it. Fails as @@gl_steps.

## Writes

A write covers some cells of one layer, given under each function. Once its
earlier checks pass, the call is an attempt on that layer. A store may
script given attempts on a layer to fail with `busy`; a busy write changes
nothing, and calling it again is a new attempt. Then, if any covered cell is
inside a lock, the write fails with `locked` and changes nothing. Otherwise
it writes every covered cell and returns how many cells changed value.

### @@gl_set(«mapname, layer, at, value»)

Covers one cell. Returns the value it held before, not a count.

### @@gl_fill_rect(«mapname, layer, rect, value»)

Covers the rect, setting each cell to `value`.

### @@gl_fill_line(«mapname, layer, line, value»)

Covers a polyline's cells, setting each to `value`. Checks as
@@gl_read_line.

### @@gl_flood(«mapname, layer, seed, value»)

Covers the seed's region, setting each cell to `value`.

### @@gl_replace(«mapname, layer, rect, was, now»)

Covers the cells of the rect that hold `was`, setting each to `now`.

### @@gl_shift(«mapname, layer, rect, delta»)

Covers the rect, adding `delta` to each cell. `delta` must be a valid
value. Fails with `invalid` (as its own check) if any result would not be a
valid value.

### @@gl_write_rect(«mapname, layer, rect, values»)

Covers the rect, setting its cells to `values`, row by row from the top and
left to right in each row. Fails with `invalid` (as its own check) unless
there are exactly `w * h` values, each a valid value.

### @@gl_copy_rect(«mapname, src, rect, dst, at»)

Copies the cells of `rect` on layer `src` to the same-sized rect at `at` on
layer `dst`, which it covers and which must be inside the map
(`out_of_bounds`). `src` is checked before `dst`; they may be the same layer,
and the source is read before anything is written.

### @@gl_stamp(«mapname, src, rect, dst, at, clear»)

As @@gl_copy_rect, but covers and copies only the cells whose source value is
not `clear`.

## Locks

Locks are numbered per map. Locks never stop reads or changes to layers as
a whole.

### @@gl_lock(«mapname, rect»)

Locks a rect and returns its number: one more than the largest number among
the map's locks, or 1 if it has none. Fails with `full` if the map holds 64
locks.

### @@gl_unlock(«mapname, id»)

Removes a lock. Fails with `not_found` if the map has no lock `id`.

### @@gl_locks(«mapname»)

The map's locks as pairs of number and rect, in ascending order of number.

### @@gl_is_locked(«mapname, at»)

Whether any lock holds the cell.

## Errors

`invalid`, `not_found`, `conflict`, `out_of_bounds`, `busy`, `locked`,
`unreachable`, `full`. Messages are for people; programs should branch on
the kind only.
